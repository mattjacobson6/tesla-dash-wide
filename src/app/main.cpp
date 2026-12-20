// M3: HUD driven by the BLE FF02 transmitter (or the demo drive). First boot shows the transmitter picker.
//   HUD (live):  long-press = diagnostics.   Demo: tap = next scenario, long-press = back to the live HUD (or the picker if no transmitter is saved).
#include <Arduino.h>
#include <lvgl.h>
#include <stdio.h>
#include "core/options.h"
#include "hal/display.h"
#include "hal/settings.h"
#include "hal/touch.h"
#include "sources/ble_ff02.h"
#ifdef HUD_DEV  // dev build only: decoder self-test, Wi-Fi capture recorder, demo drive, diagnostics pages
#include "core/ff02_selftest.h"
#include "sources/capture.h"
#include "sources/demo.h"
#endif
#include "ui/hud.h"
#include "ui/screens.h"

namespace {

enum class Mode { Pick, Live, Demo };
Mode mode = Mode::Pick;
sources::BleFf02 ble;
#ifdef HUD_DEV
sources::DemoSource demo;
#endif
core::Telemetry tel;
sources::BlePeer sorted[24];
int n_sorted = 0;
#ifdef HUD_DEV
char selftest_line[160] = "selftest: n/a";

const char *state_name(sources::BleState s) {
  switch (s) {
    case sources::BleState::NoDevice: return "no transmitter";
    case sources::BleState::Scanning: return "scanning";
    case sources::BleState::Connecting: return "connecting";
    case sources::BleState::Discovering: return "discovering FF02";
    case sources::BleState::Subscribing: return "subscribing";
    case sources::BleState::Live: return "live";
    case sources::BleState::Retry: return "retrying";
  }
  return "?";
}
#endif

void go_pick() {
  mode = Mode::Pick;
  ui::diag_show(false);
  ui::picker_show(true);
  ble.start_scan(true);
}

void on_pick(int i) {
  if (i < 0 || i >= n_sorted) return;
  ble.select(sorted[i]);
  mode = Mode::Live;
  ui::picker_show(false);
}
void on_rescan() { ble.start_scan(true); }
void on_forget() { ble.forget(); go_pick(); }
void on_close() { ui::diag_show(false); }
void on_pick_long() { ui::diag_show(true); }  // settings are reachable from the transmitter list too, before anything is paired
#ifdef HUD_DEV
void on_demo() { mode = Mode::Demo; ui::picker_show(false); ui::diag_show(false); }
int diag_page = 0;
void on_next() { diag_page ^= 1; }
void on_cap_open() { ui::cap_show(true); }
void on_cap_back() { ui::cap_show(false); }
void on_cap_mark(int label) { capture::mark(label, millis()); }
void on_cap_wifi() { capture::wifi_toggle(); }
void on_cap_clear() { capture::clear(); }
void on_click(lv_event_t *) { if (mode == Mode::Demo) demo.next(millis()); }
#endif

void on_long(lv_event_t *) {
#ifdef HUD_DEV
  if (mode == Mode::Demo) { if (ble.has_saved()) mode = Mode::Live; else go_pick(); return; }  // back to the live HUD when a transmitter is saved
#endif
  if (mode == Mode::Live) ui::diag_show(true);
}

void update_picker() {
  sources::BlePeer all[24];
  const int n = ble.peers(all, 24);
  n_sorted = 0;
  for (int pass = 0; pass < 2; pass++)  // named devices first, strongest first within each group
    for (int i = 0; i < n; i++)
      if ((all[i].name[0] != 0) == (pass == 0)) sorted[n_sorted++] = all[i];
  const sources::BleStatus st = ble.status();
  const char *msg = st.state == sources::BleState::Scanning ? "SCANNING..." : "TAP RESCAN FOR MORE";
  ui::picker_set_peers(sorted, n_sorted, msg);
  if (st.state == sources::BleState::NoDevice && n_sorted == 0) ble.start_scan(false);  // keep looking until something shows up
}

#ifdef HUD_DEV
void hex8(char *out, const uint8_t *b) {
  for (int i = 0; i < 8; i++) snprintf(out + i * 3, 4, "%02x ", b[i]);
}

void update_diag_ids() {
  const core::Ff02Decoder &dec = ble.decoder();
  char b[1100];
  int n = snprintf(b, sizeof b, "page 2/2   IDs seen: %d%s   frames %lu\n", dec.census_count(), dec.census_dropped() ? " (FULL)" : "", (unsigned long)dec.frames());
  const uint16_t watch[] = {0x1399, 0x12B9, 0x02E9, 0x03DF, 0x039B};
  for (uint16_t id : watch) {
    const core::IdCensus *c = dec.find(id);
    if (!c) {
      n += snprintf(b + n, sizeof b - n, "%04X not received\n", id);
      continue;
    }
    char last[28], chg[28];
    uint8_t ch[8];
    for (int i = 0; i < 8; i++) ch[i] = c->any_one[i] & c->any_zero[i];  // bits that have been both 1 and 0
    hex8(last, c->last);
    hex8(chg, ch);
    n += snprintf(b + n, sizeof b - n, "%04X n=%lu last %s| varies %s\n", id, (unsigned long)c->count, last, chg);
  }
  n += snprintf(b + n, sizeof b - n, "all:");
  for (int i = 0; i < dec.census_count() && n < (int)sizeof b - 8; i++) n += snprintf(b + n, sizeof b - n, " %04X", dec.census(i).id);
  ui::diag_set_text(b);
}

void update_diag(uint32_t now) {
  if (diag_page == 1) {
    update_diag_ids();
    return;
  }
  const sources::BleStatus st = ble.status();
  const core::Ff02State &d = ble.decoded();
  char b[900];
  int n = snprintf(b, sizeof b, "BLE %s   device: %s   rssi %d   connects %lu   %s\n", state_name(st.state), st.device,
                   st.rssi, (unsigned long)st.connects, st.error);
  n += snprintf(b + n, sizeof b - n, "packets %lu (%.1f/s)   frames %lu (%.0f/s)   bad %lu   last data %s ms ago\n",
                (unsigned long)st.packets, st.pkts_per_s, (unsigned long)st.frames, st.frames_per_s,
                (unsigned long)st.bad_packets, st.age_ms == 0xFFFFFFFF ? "--" : String(st.age_ms).c_str());
  if (st.state != sources::BleState::Live) {
    for (int i = 0; i < 6; i++)
      if (st.log[i][0]) n += snprintf(b + n, sizeof b - n, "%s\n", st.log[i]);
  } else {
    using F = core::Ff02State;
    n += snprintf(b + n, sizeof b - n, "decoded:%s%s%s%s%s%s%s%s%s%s%s\n", d.decoded_has(F::F_SPEED) ? " speed" : "",
                  d.decoded_has(F::F_BATTERY) ? " soc" : "", d.decoded_has(F::F_RANGE) ? " range" : "",
                  d.decoded_has(F::F_GEAR) ? " gear" : "", d.decoded_has(F::F_POWER) ? " power" : "",
                  d.decoded_has(F::F_TURN) ? " turn" : "", (d.decoded_has(F::F_BLIND_L) || d.decoded_has(F::F_BLIND_R)) ? " blind" : "",
                  d.decoded_has(F::F_LIMIT) ? " limit" : "", d.decoded_has(F::F_ASSIST) ? " assist" : "",
                  d.decoded_has(F::F_BRAKE) ? " brake" : "", d.decoded_has(F::F_CRUISE) ? " cruise" : "");
    n += snprintf(b + n, sizeof b - n, "speed %.1f kph (ui %u %s%s)   gear %c   soc %d [033A %d, 0292 %d.%d]   range %d mi   power %.1f kW\n", d.speed_kph,
                  d.ui_speed_raw, d.speed_metric ? "kph" : "mph", d.have_ui_speed ? " ok" : " ignored", d.gear ? d.gear : '-',
                  d.battery_pct, d.soc_033a, d.soc_292_tenths >= 0 ? d.soc_292_tenths / 10 : -1, d.soc_292_tenths >= 0 ? d.soc_292_tenths % 10 : 0, d.range_raw_mi, d.power_kw);
    n += snprintf(b + n, sizeof b - n, "0292 soc x10: min %d  ui %d  max %d  ave %d\n", d.soc_292_min, d.soc_292_tenths, d.soc_292_max, d.soc_292_ave);
    n += snprintf(b + n, sizeof b - n, "raw limit %d   raw cruise %.0f (%s)   assist %d   hands-on %d   signals L%d R%d   blind L%d R%d\n", d.limit_kph,
                  d.cruise_kph, d.cruise_active ? "on" : "off", d.autosteer, d.hands, d.turn_l, d.turn_r, d.blind_l, d.blind_r);
    n += snprintf(b + n, sizeof b - n, "car screen mode: %s (0x03DF bit 22)\n", d.decoded_has(F::F_DISPLAY) ? (d.display_dark ? "NIGHT" : "DAY") : "not received");
  }
  snprintf(b + n, sizeof b - n, "%s", selftest_line);
  (void)now;
  ui::diag_set_text(b);
}

void update_cap() {
  const capture::Stats s = capture::stats();
  char b[520];
  int n = snprintf(b, sizeof b, "CAPTURE   %s   changes recorded %lu / %lu   segments %lu   IDs %lu   frames %lu\n", s.ok ? "recording" : "OFF (no PSRAM)",
                   (unsigned long)s.records, (unsigned long)s.capacity, (unsigned long)s.segments, (unsigned long)s.ids, (unsigned long)s.frames);
  if (s.last_label >= 0) n += snprintf(b + n, sizeof b - n, "last mark: %s at %lu s\n", capture::label_name(s.last_label), (unsigned long)(s.last_mark_ms / 1000));
  else n += snprintf(b + n, sizeof b - n, "tap the state you are in to mark it, then change state and mark again\n");
  if (capture::wifi_active())
    snprintf(b + n, sizeof b - n, "Wi-Fi: %s\njoin \"%s\" password %s, open http://192.168.4.1", capture::wifi_status(), capture::wifi_ssid(), capture::wifi_pass());
  else
    snprintf(b + n, sizeof b - n, "Wi-Fi off: tap WI-FI when parked to download the log on your phone   (free memory %lu KB)", (unsigned long)(ESP.getFreeHeap() / 1024));
  ui::cap_set_text(b);
}
#endif

// Backlight follows the car's day/night screen mode (0x03DF): the night level is a setting, day is full brightness.
// While the settings page is open the night level is shown regardless, so +/- can be judged by eye.
int8_t preview_night = -1;  // while the settings page is open: the level being edited (0 day, 1 night); -1 = follow the car

void update_backlight(uint32_t now) {
  static uint8_t seen = 0;  // last known mode, kept through stale gaps so the screen doesn't jump back to bright
  if (tel.fresh && tel.display) seen = tel.display;
  if (!ui::settings_visible()) preview_night = -1;
  const bool night = preview_night >= 0 ? preview_night == 1 : seen == 2;
  hal::backlight_set(night ? hal::settings().night_pct : hal::settings().day_pct);
  hal::backlight_tick(now);
}

void refresh_settings_ui() {
  const core::Options &o = core::options();
  ui::options_set_values(o.kmh, o.km, o.euro_sign, o.flip);
  ui::settings_set_values(hal::settings().day_pct, hal::settings().night_pct, hal::settings().batt_mode);
  ui::hud_set_battery_mode(hal::settings().batt_mode);
}
void on_bright_step(int which, int d) {
  hal::Settings &s = hal::settings();
  uint8_t &level = which == 0 ? s.day_pct : s.night_pct;
  const int v = (int)level + d * 10;
  level = (uint8_t)(v < 10 ? 10 : v > 100 ? 100 : v);
  preview_night = which == 1 ? 1 : 0;  // show the level just changed so it can be judged by eye
  hal::settings_save();
  refresh_settings_ui();
}
void on_opt_toggle(int which) {  // dev build: the compile-time options, changeable on the device
  core::Options &o = core::options();
  bool *f[4] = {&o.kmh, &o.km, &o.euro_sign, &o.flip};
  if (which < 0 || which > 3) return;
  *f[which] = !*f[which];
  hal::settings_save();
  refresh_settings_ui();
  lv_obj_invalidate(lv_scr_act());  // flip changes every pixel; the other options just relabel
}
void on_batt_toggle() {
  hal::settings().batt_mode = (hal::settings().batt_mode + 1) % 3;  // percent -> miles -> both
  hal::settings_save();
  refresh_settings_ui();
}

void tick(lv_timer_t *) {
  const uint32_t now = millis();
  update_backlight(now);
  if (mode == Mode::Pick) {
    update_picker();
    return;
  }
#ifdef HUD_DEV
  if (mode == Mode::Demo) {
    demo.poll(now, tel);
    ui::hud_set_caption(demo.caption());
  } else
#endif
  {
    ble.poll(now, tel);
#ifdef HUD_DEV
    ui::hud_set_caption("");
#endif
    const sources::BleStatus st = ble.status();
    char m[64];
    if (st.state == sources::BleState::Live) snprintf(m, sizeof m, "CONNECTED - WAITING FOR DATA");
    else if (st.state == sources::BleState::Retry) snprintf(m, sizeof m, "RETRYING - %s", st.error);
    else snprintf(m, sizeof m, "CONNECTING TO %s", st.device);
    ui::hud_set_stale_text(m);
#ifdef HUD_DEV
    if (ui::diag_visible()) update_diag(now);
    if (ui::cap_visible()) update_cap();
#endif
  }
  ui::hud_update(tel);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  hal::settings_load();
  lv_init();
  if (!hal::display_init()) while (true) delay(1000);
  ui::hud_init();
  if (hal::touch_init()) hal::touch_register_lvgl();
#ifdef HUD_DEV
  ui::ScreenCallbacks cb{on_pick, on_demo, on_rescan, on_forget, on_close, on_next, on_cap_open, on_cap_back, on_cap_mark, on_cap_wifi, on_cap_clear, on_bright_step, on_batt_toggle, on_pick_long, on_opt_toggle};
#else
  ui::ScreenCallbacks cb{on_pick, nullptr, on_rescan, on_forget, on_close, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, on_bright_step, on_batt_toggle, on_pick_long};
#endif
  ui::screens_init(cb);
  refresh_settings_ui();

#ifdef HUD_DEV
  char rep[120];
  int total = 0;
  const int fails = core::ff02_selftest(rep, sizeof rep, &total);
  if (fails < 0) snprintf(selftest_line, sizeof selftest_line, "decoder selftest: vectors not built in");
  else snprintf(selftest_line, sizeof selftest_line, "decoder selftest: %d/%d pass %s", total - fails, total, rep);
#endif

#ifdef HUD_DEV
  lv_obj_add_event_cb(lv_scr_act(), on_click, LV_EVENT_CLICKED, nullptr);
#endif
  lv_obj_add_event_cb(lv_scr_act(), on_long, LV_EVENT_LONG_PRESSED, nullptr);

#ifdef HUD_DEV
  capture::begin();
#endif
  ble.begin();
  if (ble.has_saved()) {
    mode = Mode::Live;
  } else {
    go_pick();
  }
  lv_timer_create(tick, 50, nullptr);
}

void loop() {
  lv_timer_handler();
  delay(5);
}
