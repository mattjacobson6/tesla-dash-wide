#include "ble_ff02.h"
#ifdef HUD_DEV
#include "capture.h"
#endif
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <esp_timer.h>

namespace sources {
namespace {

constexpr uint16_t FF02 = 0xFF02;
constexpr int RING = 16, PKT_MAX = 256;
constexpr int MAX_PEERS = 24;
constexpr uint32_t STALE_MS = 1500;
constexpr uint32_t SILENCE_MS = 10000;  // live link with no packets this long is torn down and re-established

struct Pkt { uint16_t len; uint8_t d[PKT_MAX]; };
Pkt ring[RING];
volatile uint8_t ring_head = 0, ring_tail = 0;  // head = next write
portMUX_TYPE ring_mux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t pk_total = 0;

SemaphoreHandle_t mtx;  // guards peers[], saved, status fields below
BlePeer peers_[MAX_PEERS];
int n_peers = 0;
struct { char addr[18]; uint8_t type; char name[28]; bool valid; } saved{};
BleStatus st;
volatile bool want_scan = false, want_forget = false, want_reconnect = false;
volatile bool link_up = false;
NimBLEClient *client = nullptr;
Preferences prefs;

char logbuf[6][64];
void dbg(const char *fmt, ...) {  // keep the last 6 lines for the diagnostics page
  char line[64];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  xSemaphoreTake(mtx, portMAX_DELAY);
  for (int i = 0; i < 5; i++) memcpy(logbuf[i], logbuf[i + 1], sizeof logbuf[i]);
  strlcpy(logbuf[5], line, sizeof logbuf[5]);
  xSemaphoreGive(mtx);
}

void set_state(BleState s, const char *err = "") {
  xSemaphoreTake(mtx, portMAX_DELAY);
  st.state = s;
  strlcpy(st.error, err, sizeof st.error);
  xSemaphoreGive(mtx);
}

int fail_streak = 0;
volatile uint32_t last_rx_ms = 0, live_since_ms = 0;

// Hard deadline for the whole connect -> discover -> subscribe path (the ScreenMate HUD uses 30 s; a silent
// peer otherwise stalls NimBLE's ATT procedure for its full 30 s timeout). Fires from the esp_timer
// task and terminates the link, which unblocks the radio task.
esp_timer_handle_t setup_timer = nullptr;
void setup_deadline_cb(void *) {
  if (client && client->isConnected()) {
    dbg("setup timed out, dropping link");
    ble_gap_terminate(client->getConnId(), BLE_ERR_REM_USER_CONN_TERM);
  }
}
void arm_setup_deadline(uint32_t ms) {
  if (!setup_timer) {
    esp_timer_create_args_t a{};
    a.callback = setup_deadline_cb;
    a.name = "ble_setup";
    esp_timer_create(&a, &setup_timer);
  }
  esp_timer_stop(setup_timer);
  esp_timer_start_once(setup_timer, (uint64_t)ms * 1000);
}
void cancel_setup_deadline() { if (setup_timer) esp_timer_stop(setup_timer); }

void on_notify(NimBLERemoteCharacteristic *, uint8_t *data, size_t len, bool) {
  pk_total++;
  last_rx_ms = millis();
  portENTER_CRITICAL(&ring_mux);
  Pkt &p = ring[ring_head];
  p.len = len > PKT_MAX ? 0 : (uint16_t)len;  // oversized packets are queued as empty and counted as bad
  if (p.len) memcpy(p.d, data, len);
  ring_head = (ring_head + 1) % RING;
  if (ring_head == ring_tail) ring_tail = (ring_tail + 1) % RING;  // overwrite oldest
  portEXIT_CRITICAL(&ring_mux);
}

class ClientCb : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient *) override { link_up = false; dbg("link lost"); }
  void onAuthenticationComplete(ble_gap_conn_desc *d) override {
    dbg("auth done: enc %d bonded %d", d->sec_state.encrypted, d->sec_state.bonded);
  }
} client_cb;

class ScanCb : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice *d) override {
    std::string addr = d->getAddress().toString();
    std::string name = d->haveName() ? d->getName() : "";
    xSemaphoreTake(mtx, portMAX_DELAY);
    int i = 0;
    for (; i < n_peers; i++) if (strcmp(peers_[i].addr, addr.c_str()) == 0) break;
    if (i == n_peers && n_peers < MAX_PEERS) n_peers++;
    if (i < MAX_PEERS) {
      BlePeer &p = peers_[i];
      strlcpy(p.addr, addr.c_str(), sizeof p.addr);
      if (!name.empty() || i == n_peers - 1) strlcpy(p.name, name.c_str(), sizeof p.name);
      p.addr_type = d->getAddress().getType();
      p.rssi = (int8_t)d->getRSSI();
    }
    xSemaphoreGive(mtx);
  }
} scan_cb;

bool connect_and_subscribe() {
  char addr[18], name[28];
  uint8_t type;
  xSemaphoreTake(mtx, portMAX_DELAY);
  strlcpy(addr, saved.addr, sizeof addr);
  strlcpy(name, saved.name, sizeof name);
  type = saved.type;
  xSemaphoreGive(mtx);

  set_state(BleState::Connecting);
  if (client) {
    if (client->isConnected()) client->disconnect();
    NimBLEDevice::deleteClient(client);
    client = nullptr;
  }
  client = NimBLEDevice::createClient();
  client->setClientCallbacks(&client_cb, false);
  dbg("connecting %s type %u", addr, type);
  client->setConnectionParams(12, 24, 0, 400);
  client->setConnectTimeout(5);  // short air attempts keep a late-waking transmitter responsive
  dbg("bonds stored: %d", NimBLEDevice::getNumBonds());
  if (!client->connect(NimBLEAddress(std::string(addr), type))) {
    fail_streak++;
    dbg("connect failed, err %d (try %d)", client->getLastError(), fail_streak);
    if (fail_streak % 3 == 0) {  // stale pairing keys can make a transmitter refuse us; start clean
      NimBLEDevice::deleteBond(NimBLEAddress(std::string(addr), type));
      dbg("cleared bond for %s", addr);
    }
    set_state(BleState::Retry, "connect failed");
    return false;
  }
  arm_setup_deadline(12000);
  dbg("connected, mtu %u, rssi %d", client->getMTU(), client->getRssi());
  set_state(BleState::Discovering);
  // Discovery strategy: 2 = secure the link first, then enumerate (the one that works on this transmitter, so it goes
  // first); on failures it rotates through 0 = plain enumeration and 1 = direct FF01/FF02 lookup as fallbacks.
  const int strategy = (fail_streak + 2) % 3;
  dbg("strategy %d", strategy);
  if (strategy == 2) {
    const uint32_t ts = millis();
    const bool sec = client->secureConnection();
    dbg("pre-pair: %s in %lu ms", sec ? "ok" : "failed", (unsigned long)(millis() - ts));
  }
  NimBLERemoteCharacteristic *found = nullptr;
  int count = 0;
  uint32_t t0 = millis();
  std::vector<NimBLERemoteService *> *services = nullptr;
  if (strategy == 1) {
    NimBLERemoteService *svc = client->getService(NimBLEUUID((uint16_t)0xFF01));
    dbg("svc FF01: %s in %lu ms", svc ? "found" : "missing", (unsigned long)(millis() - t0));
    if (svc) {
      NimBLERemoteCharacteristic *c = svc->getCharacteristic(NimBLEUUID((uint16_t)FF02));
      dbg("chr FF02: %s%s", c ? "found" : "missing", c && c->canNotify() ? " (notify)" : "");
      if (c && c->canNotify()) { found = c; count = 1; }
    }
  } else {
    services = client->getServices(true);
    dbg("services: %d in %lu ms", services ? (int)services->size() : -1, (unsigned long)(millis() - t0));
  }
  if (services) {
    for (auto *svc : *services) {
      auto *chars = svc->getCharacteristics(true);
      dbg("svc %s: %d chars", svc->getUUID().toString().c_str(), chars ? (int)chars->size() : -1);
      if (!chars) continue;
      for (auto *c : *chars) {
        dbg(" chr %s %s%s%s%s", c->getUUID().toString().c_str(), c->canRead() ? "R" : "", c->canWrite() ? "W" : "",
            c->canNotify() ? "N" : "", c->canIndicate() ? "I" : "");
        if (c->getUUID().equals(NimBLEUUID((uint16_t)FF02)) && c->canNotify()) {
          found = c;
          count++;
        }
      }
    }
  }
  if (count != 1) {
    cancel_setup_deadline();
    client->disconnect();
    fail_streak++;
    set_state(BleState::Retry, count == 0 ? "no notifying FF02" : "ambiguous FF02");
    return false;
  }
  set_state(BleState::Subscribing);
  bool ok = found->subscribe(true, on_notify, true);
  dbg("subscribe: %s", ok ? "ok" : "failed, trying to pair");
  if (!ok) {  // some transmitters need an encrypted link before the CCCD write is accepted
    const bool sec = client->secureConnection();
    dbg("secureConnection: %s", sec ? "ok" : "failed");
    ok = found->subscribe(true, on_notify, true);
    dbg("subscribe again: %s", ok ? "ok" : "failed");
  }
  cancel_setup_deadline();
  if (!ok) {
    client->disconnect();
    fail_streak++;
    set_state(BleState::Retry, "subscribe failed");
    return false;
  }
  fail_streak = 0;
  live_since_ms = last_rx_ms = millis();
  xSemaphoreTake(mtx, portMAX_DELAY);
  st.connects++;
  strlcpy(st.device, name[0] ? name : addr, sizeof st.device);
  xSemaphoreGive(mtx);
  link_up = true;
  set_state(BleState::Live);
  return true;
}

void radio_task(void *) {
  for (;;) {
    if (want_forget) {
      want_forget = false;
      if (client && client->isConnected()) client->disconnect();
      link_up = false;
      prefs.begin("hud", false);
      prefs.remove("addr");
      prefs.end();
      xSemaphoreTake(mtx, portMAX_DELAY);
      saved.valid = false;
      st.device[0] = 0;
      xSemaphoreGive(mtx);
      set_state(BleState::NoDevice);
    }
    bool have;
    xSemaphoreTake(mtx, portMAX_DELAY);
    have = saved.valid;
    xSemaphoreGive(mtx);

    if (want_scan) {
      want_scan = false;
      NimBLEScan *scan = NimBLEDevice::getScan();
      const BleState prev = [] { xSemaphoreTake(mtx, portMAX_DELAY); BleState x = st.state; xSemaphoreGive(mtx); return x; }();
      set_state(BleState::Scanning);
      scan->setAdvertisedDeviceCallbacks(&scan_cb, false);
      scan->setActiveScan(true);
      scan->setInterval(100);
      scan->setWindow(80);
      scan->start(10, false);  // blocking 10 s window (duration, is_continue); results arrive via the callback
      scan->stop();
      xSemaphoreTake(mtx, portMAX_DELAY);
      const bool now_have = saved.valid;
      xSemaphoreGive(mtx);
      set_state(now_have ? (link_up ? BleState::Live : prev) : BleState::NoDevice);
      continue;
    }
    if (want_reconnect) {
      want_reconnect = false;
      if (client && client->isConnected()) client->disconnect();
      link_up = false;
    }
    if (!have) {
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }

    if (link_up && client && client->isConnected()) {
      vTaskDelay(pdMS_TO_TICKS(200));
      xSemaphoreTake(mtx, portMAX_DELAY);
      st.rssi = client->getRssi();
      xSemaphoreGive(mtx);
      if (millis() - last_rx_ms > SILENCE_MS) {  // subscribed but nothing arriving: the link is not useful, start over
        dbg("no data for %lu s, reconnecting", (unsigned long)(SILENCE_MS / 1000));
        client->disconnect();
        link_up = false;
      }
      continue;
    }
    link_up = false;
    if (!connect_and_subscribe()) {
      const uint32_t backoff_ms = fail_streak <= 1 ? 1000 : fail_streak == 2 ? 2000 : fail_streak == 3 ? 4000 : 5000;
      for (uint32_t i = 0; i < backoff_ms / 100 && !want_forget; i++) vTaskDelay(pdMS_TO_TICKS(100));
    }
  }
}

}  // namespace

void BleFf02::begin() {
  mtx = xSemaphoreCreateMutex();
  prefs.begin("hud", true);
  String a = prefs.getString("addr", "");
  String n = prefs.getString("name", "");
  saved.type = prefs.getUChar("atype", 0);
  prefs.end();
  if (a.length() == 17) {
    strlcpy(saved.addr, a.c_str(), sizeof saved.addr);
    strlcpy(saved.name, n.c_str(), sizeof saved.name);
    saved.valid = true;
    strlcpy(st.device, saved.name[0] ? saved.name : saved.addr, sizeof st.device);
  }
  NimBLEDevice::init("tesla-dash-wide");
  NimBLEDevice::setMTU(247);
  NimBLEDevice::setSecurityAuth(true, false, true);  // bonding, no MITM, secure connections
  NimBLEDevice::setPower(ESP_PWR_LVL_P6);
  xTaskCreatePinnedToCore(radio_task, "radio", 8192, nullptr, 2, nullptr, 0);
}

bool BleFf02::has_saved() const { return saved.valid; }
void BleFf02::start_scan(bool clear) {
  if (clear) {
    xSemaphoreTake(mtx, portMAX_DELAY);
    n_peers = 0;
    xSemaphoreGive(mtx);
  }
  want_scan = true;
}

int BleFf02::peers(BlePeer *out, int max) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  int n = n_peers < max ? n_peers : max;
  for (int i = 0; i < n; i++) out[i] = peers_[i];
  xSemaphoreGive(mtx);
  for (int i = 1; i < n; i++)  // strongest first (insertion sort, n is small)
    for (int j = i; j > 0 && out[j].rssi > out[j - 1].rssi; j--) { BlePeer t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
  return n;
}

void BleFf02::select(const BlePeer &p) {
  prefs.begin("hud", false);
  prefs.putString("addr", p.addr);
  prefs.putString("name", p.name);
  prefs.putUChar("atype", p.addr_type);
  prefs.end();
  xSemaphoreTake(mtx, portMAX_DELAY);
  strlcpy(saved.addr, p.addr, sizeof saved.addr);
  strlcpy(saved.name, p.name, sizeof saved.name);
  saved.type = p.addr_type;
  saved.valid = true;
  xSemaphoreGive(mtx);
  NimBLEDevice::getScan()->stop();
  want_reconnect = true;
}

void BleFf02::forget() { want_forget = true; }

BleStatus BleFf02::status() const {
  xSemaphoreTake(mtx, portMAX_DELAY);
  BleStatus s = st;
  xSemaphoreGive(mtx);
  s.packets = pk_total;
  s.frames = dec_.frames();
  s.bad_packets = dec_.dropped_packets();
  s.pkts_per_s = pps_;
  s.frames_per_s = fps_;
  s.decoded = dec_.state().decoded;
  xSemaphoreTake(mtx, portMAX_DELAY);
  memcpy(s.log, logbuf, sizeof s.log);
  xSemaphoreGive(mtx);
  s.age_ms = last_pkt_ms_ ? millis() - last_pkt_ms_ : 0xFFFFFFFF;
  return s;
}

uint32_t BleFf02::ms_since_data(uint32_t now) const { return last_pkt_ms_ ? now - last_pkt_ms_ : 0xFFFFFFFF; }

void BleFf02::poll(uint32_t now, core::Telemetry &out) {
  Pkt p;
  for (;;) {
    bool got = false;
    portENTER_CRITICAL(&ring_mux);
    if (ring_tail != ring_head) {
      p = ring[ring_tail];
      ring_tail = (ring_tail + 1) % RING;
      got = true;
    }
    portEXIT_CRITICAL(&ring_mux);
    if (!got) break;
    last_pkt_ms_ = now;
#ifdef HUD_DEV
    capture::feed(p.d, p.len, now);
#endif
    dec_.consume(p.d, p.len, now);
  }
  if (now - stat_ms_ >= 1000) {
    const float dt = (now - stat_ms_) / 1000.0f;
    pps_ = (pk_total - stat_pk_) / dt;
    fps_ = (dec_.frames() - stat_fr_) / dt;
    stat_ms_ = now;
    stat_pk_ = pk_total;
    stat_fr_ = dec_.frames();
  }
  const bool fresh = link_up && last_pkt_ms_ && (now - last_pkt_ms_) < STALE_MS && dec_.last_update_ms() != 0;
  out = core::to_telemetry(dec_.state(), fresh);
}

}  // namespace sources
