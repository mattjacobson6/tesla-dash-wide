#include "capture.h"
#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <stdio.h>
#include <string.h>

namespace capture {
namespace {

// Frame IDs are 11-bit CAN IDs with a bus/flag nibble on top (0x0xxx, 0x1xxx, 0x2xxx, ...). Index = bus * 0x800 + (id & 0x7FF).
constexpr uint32_t ID_SPACE = 0x2000;      // 4 buses x 0x800. IDs with bit 11 set or bus > 3 are counted but not stored
inline bool id_key(uint32_t id, uint32_t &k) {
  if (id >= 0x4000 || (id & 0x800)) return false;
  k = ((id >> 12) << 11) | (id & 0x7FF);
  return true;
}
inline uint32_t key_id(uint32_t k) { return ((k >> 11) << 12) | (k & 0x7FF); }
constexpr int MAX_SEG = 16;
constexpr size_t RAW_BYTES = 4u * 1024 * 1024;
constexpr uint32_t WIFI_AUTO_OFF_MS = 10 * 60 * 1000;

const char *const LABELS[N_LABELS] = {"PARKED", "MANUAL", "FSD ON", "LANE CHG", "TAKEOVER", "OTHER"};

struct __attribute__((packed)) Rec {  // id 0xFFFF = marker, d[0] = label
  uint32_t t;
  uint16_t id;
  uint8_t d[8];
};
struct SegStat {
  uint32_t count;
  uint8_t one[8];   // OR of payloads
  uint8_t zero[8];  // OR of inverted payloads
};

Rec *raw = nullptr;
uint32_t raw_cap = 0;
volatile uint32_t raw_n = 0;
uint8_t (*last)[8] = nullptr;     // last payload per ID
uint8_t *seen = nullptr;          // per ID flag
SegStat *seg[MAX_SEG] = {};
int8_t seg_label[MAX_SEG];
uint32_t seg_t[MAX_SEG];
volatile int nseg = 0;
uint32_t n_frames = 0, n_ids = 0, n_oob = 0;
bool ready = false;

void reset_state() {
  raw_n = 0;
  memset(seen, 0, ID_SPACE);
  for (int i = 0; i < MAX_SEG; i++)
    if (seg[i]) { heap_caps_free(seg[i]); seg[i] = nullptr; }
  seg[0] = (SegStat *)heap_caps_calloc(ID_SPACE, sizeof(SegStat), MALLOC_CAP_SPIRAM);
  seg_label[0] = -1;
  seg_t[0] = millis();
  nseg = seg[0] ? 1 : 0;
  n_frames = n_ids = n_oob = 0;
}

// ---- Wi-Fi export ----------------------------------------------------------------------------------------------
volatile bool wifi_on = false, wifi_stop = false;
char ssid[20] = "", pass[12] = "";
WebServer *srv = nullptr;
uint32_t wifi_started = 0;
char wifi_msg[80] = "";  // human-readable Wi-Fi state for the on-screen status
volatile bool wifi_up = false;

void hex(char *o, const uint8_t *b) { for (int i = 0; i < 8; i++) snprintf(o + i * 2, 3, "%02x", b[i]); }

void send_attachment_header(const char *name) {
  char h[64];
  snprintf(h, sizeof h, "attachment; filename=%s", name);
  srv->sendHeader("Content-Disposition", h);
  srv->setContentLength(CONTENT_LENGTH_UNKNOWN);
}

void h_root() {
  const Stats s = stats();
  char b[700];
  snprintf(b, sizeof b,
           "<html><body style='font-family:sans-serif;font-size:20px'><h2>tesla-dash-wide capture</h2>"
           "<p>segments %lu &middot; ids %lu &middot; frames %lu &middot; raw records %lu/%lu</p>"
           "<p><a href='/segments.csv'>segments.csv</a> (per-state bit summary, small)</p>"
           "<p><a href='/raw.csv'>raw.csv</a> (every changed payload with timestamps, large)</p></body></html>",
           (unsigned long)s.segments, (unsigned long)s.ids, (unsigned long)s.frames, (unsigned long)s.records, (unsigned long)s.capacity);
  srv->send(200, "text/html", b);
}

void h_segments() {
  send_attachment_header("segments.csv");
  srv->send(200, "text/csv", "");
  srv->sendContent("seg,label,t_start_ms,id,count,one,zero\n");
  char buf[1500];
  size_t n = 0;
  const int ns = nseg;
  for (int s = 0; s < ns; s++) {
    const char *lab = seg_label[s] < 0 ? "START" : LABELS[seg_label[s]];
    for (uint32_t id = 0; id < ID_SPACE; id++) {
      const SegStat &st = seg[s][id];
      if (!st.count) continue;
      char one[17], zero[17];
      hex(one, st.one);
      hex(zero, st.zero);
      n += snprintf(buf + n, sizeof buf - n, "%d,%s,%lu,%04x,%lu,%s,%s\n", s, lab, (unsigned long)seg_t[s], (unsigned)key_id(id), (unsigned long)st.count, one, zero);
      if (n > sizeof buf - 120) { srv->sendContent(buf, n); n = 0; }
    }
  }
  if (n) srv->sendContent(buf, n);
  srv->sendContent("");
}

void h_raw() {
  send_attachment_header("raw.csv");
  srv->send(200, "text/csv", "");
  srv->sendContent("t_ms,id,data\n");
  char buf[1500];
  size_t n = 0;
  const uint32_t total = raw_n;
  for (uint32_t i = 0; i < total; i++) {
    const Rec &r = raw[i];
    if (r.id == 0xFFFF) n += snprintf(buf + n, sizeof buf - n, "%lu,MARK,%s\n", (unsigned long)r.t, r.d[0] < N_LABELS ? LABELS[r.d[0]] : "?");
    else {
      char d[17];
      hex(d, r.d);
      n += snprintf(buf + n, sizeof buf - n, "%lu,%04x,%s\n", (unsigned long)r.t, (unsigned)r.id, d);
    }
    if (n > sizeof buf - 80) { srv->sendContent(buf, n); n = 0; }
  }
  if (n) srv->sendContent(buf, n);
  srv->sendContent("");
}

void web_task(void *) {
  snprintf(wifi_msg, sizeof wifi_msg, "starting radio (internal free %u KB)...", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  const bool m_ok = WiFi.mode(WIFI_AP);
  const bool ap_ok = m_ok && WiFi.softAP(ssid, pass, 6, 0, 2);
  if (!ap_ok) {
    snprintf(wifi_msg, sizeof wifi_msg, "FAILED: mode %d softAP (internal free %u KB)", (int)m_ok, (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    delay(6000);  // leave the message on screen
    WiFi.mode(WIFI_OFF);
    wifi_on = false;
    vTaskDelete(nullptr);
  }
  wifi_up = true;
  srv = new WebServer(80);
  srv->on("/", h_root);
  srv->on("/segments.csv", h_segments);
  srv->on("/raw.csv", h_raw);
  srv->begin();
  wifi_started = millis();
  while (!wifi_stop && millis() - wifi_started < WIFI_AUTO_OFF_MS) {
    srv->handleClient();
    vTaskDelay(pdMS_TO_TICKS(3));
  }
  srv->stop();
  delete srv;
  srv = nullptr;
  wifi_up = false;
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  wifi_on = false;
  vTaskDelete(nullptr);
}

}  // namespace

const char *label_name(int i) { return i >= 0 && i < N_LABELS ? LABELS[i] : "START"; }

void begin() {
  raw_cap = RAW_BYTES / sizeof(Rec);
  raw = (Rec *)heap_caps_malloc(RAW_BYTES, MALLOC_CAP_SPIRAM);
  last = (uint8_t(*)[8])heap_caps_calloc(ID_SPACE, 8, MALLOC_CAP_SPIRAM);
  seen = (uint8_t *)heap_caps_calloc(ID_SPACE, 1, MALLOC_CAP_SPIRAM);
  if (!raw || !last || !seen) return;
  reset_state();
  ready = nseg > 0;
}

void feed(const uint8_t *pkt, size_t len, uint32_t now) {
  if (!ready || !pkt || len == 0 || len % 10) return;
  SegStat *cur = seg[nseg - 1];
  for (size_t off = 0; off < len; off += 10) {
    const uint32_t id = pkt[off] | (pkt[off + 1] << 8);
    const uint8_t *p = pkt + off + 2;
    n_frames++;
    uint32_t key;
    if (!id_key(id, key)) { n_oob++; continue; }
    SegStat &st = cur[key];
    st.count++;
    for (int i = 0; i < 8; i++) { st.one[i] |= p[i]; st.zero[i] |= (uint8_t)~p[i]; }
    if (!seen[key]) { seen[key] = 1; n_ids++; }
    else if (memcmp(last[key], p, 8) == 0) continue;
    memcpy(last[key], p, 8);
    if (raw_n < raw_cap) {
      Rec &r = raw[raw_n];
      r.t = now;
      r.id = (uint16_t)id;
      memcpy(r.d, p, 8);
      raw_n = raw_n + 1;
    }
  }
}

void mark(int label, uint32_t now) {
  if (!ready || label < 0 || label >= N_LABELS) return;
  if (raw_n < raw_cap) {
    Rec &r = raw[raw_n];
    r.t = now;
    r.id = 0xFFFF;
    memset(r.d, 0, 8);
    r.d[0] = (uint8_t)label;
    raw_n = raw_n + 1;
  }
  if (nseg >= MAX_SEG) return;  // out of segments: the marker stays in the raw log, stats keep accumulating in the last one
  SegStat *s = (SegStat *)heap_caps_calloc(ID_SPACE, sizeof(SegStat), MALLOC_CAP_SPIRAM);
  if (!s) return;
  const int k = nseg;
  seg[k] = s;
  seg_label[k] = (int8_t)label;
  seg_t[k] = now;
  nseg = k + 1;
}

void clear() {
  if (!ready) return;
  ready = false;
  delay(5);  // let an in-flight feed() finish (it runs on the same thread as the UI, so this is belt and braces)
  reset_state();
  ready = nseg > 0;
}

Stats stats() {
  Stats s;
  s.ok = ready;
  s.records = raw_n;
  s.capacity = raw_cap;
  s.segments = nseg;
  s.frames = n_frames;
  s.ids = n_ids;
  if (ready && nseg > 1) { s.last_label = seg_label[nseg - 1]; s.last_mark_ms = seg_t[nseg - 1]; }
  return s;
}

bool wifi_active() { return wifi_on; }
const char *wifi_ssid() { return ssid; }
const char *wifi_pass() { return pass; }
const char *wifi_status() {
  static char b[96];
  if (wifi_up) snprintf(b, sizeof b, "hotspot up at %s, %d joined", WiFi.softAPIP().toString().c_str(), (int)WiFi.softAPgetStationNum());
  else snprintf(b, sizeof b, "%s", wifi_msg);
  return b;
}

void wifi_toggle() {
  if (wifi_on) { wifi_stop = true; return; }
  if (!ready) return;
  static const char alphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";  // no look-alike characters
  for (int i = 0; i < 8; i++) pass[i] = alphabet[esp_random() % (sizeof alphabet - 1)];
  pass[8] = 0;
  snprintf(ssid, sizeof ssid, "DashWide-%04x", (unsigned)(ESP.getEfuseMac() >> 32) & 0xFFFF);
  wifi_stop = false;
  wifi_on = true;
  xTaskCreatePinnedToCore(web_task, "web", 8192, nullptr, 1, nullptr, 0);
}

}  // namespace capture
