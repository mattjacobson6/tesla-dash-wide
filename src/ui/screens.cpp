#include "screens.h"
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include "board_pins.h"

namespace ui {
namespace {

constexpr uint32_t FG = 0xF6F7F5, MUT = 0x9DA3A1, PANEL = 0x101416, LINE = 0x2C3235, ACCENT = 0x64C9FF, RED = 0xF04747;

ScreenCallbacks cbs;
lv_obj_t *v_opt, *opt_lbl[4];
lv_obj_t *v_pick, *list, *status_lbl, *v_diag, *diag_txt, *v_cap, *cap_txt, *v_set;
char sig[512];  // signature of the displayed peer list, to avoid rebuilding every second
uint32_t last_rebuild = 0;

lv_obj_t *page() {
  lv_obj_t *o = lv_obj_create(lv_scr_act());
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, UI_W, UI_H);
  lv_obj_set_style_bg_color(o, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  return o;
}

lv_obj_t *txt(lv_obj_t *p, const lv_font_t *f, uint32_t c, const char *s) {
  lv_obj_t *l = lv_label_create(p);
  lv_label_set_text(l, s);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
  return l;
}

lv_obj_t *pill(lv_obj_t *p, int x, int y, int w, int h, const char *s, uint32_t bg, uint32_t fg, lv_event_cb_t cb, void *ud) {
  lv_obj_t *b = lv_obj_create(p);
  lv_obj_remove_style_all(b);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_radius(b, h / 2, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_set_style_border_color(b, lv_color_hex(LINE), 0);
  lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t *l = txt(b, &lv_font_montserrat_12, fg, s);
  lv_obj_set_style_text_letter_space(l, 2, 0);
  lv_obj_center(l);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  return b;
}

void ev_pick_long(lv_event_t *) { if (cbs.pick_long) cbs.pick_long(); }
void ev_row(lv_event_t *e) { if (cbs.pick) cbs.pick((int)(intptr_t)lv_event_get_user_data(e)); }
void ev_demo(lv_event_t *) { if (cbs.demo) cbs.demo(); }
void ev_rescan(lv_event_t *) { if (cbs.rescan) cbs.rescan(); }
void ev_forget(lv_event_t *) { if (cbs.forget) cbs.forget(); }
void ev_close(lv_event_t *) { if (cbs.close_diag) cbs.close_diag(); }
// user data of the brightness buttons: (which << 1) | up, with which 0 = day, 1 = night
void ev_bright(lv_event_t *e) {
  const int ud = (int)(intptr_t)lv_event_get_user_data(e);
  if (cbs.bright_step) cbs.bright_step(ud >> 1, (ud & 1) ? 1 : -1);
}
void ev_batt(lv_event_t *) { if (cbs.batt_toggle) cbs.batt_toggle(); }

lv_obj_t *set_bright_lbl[2], *set_batt_btn_lbl;

void bright_row(lv_obj_t *p, int which, int y, const char *name) {
  lv_obj_t *a = txt(p, &lv_font_montserrat_16, FG, name);
  lv_obj_set_pos(a, 20, y + 10);
  pill(p, 330, y, 70, 38, "-", PANEL, FG, ev_bright, (void *)(intptr_t)(which << 1));
  set_bright_lbl[which] = txt(p, &lv_font_montserrat_20, ACCENT, "100%");
  lv_obj_set_width(set_bright_lbl[which], 88);
  lv_obj_set_style_text_align(set_bright_lbl[which], LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(set_bright_lbl[which], 409, y + 8);
  pill(p, 498, y, 70, 38, "+", PANEL, FG, ev_bright, (void *)(intptr_t)((which << 1) | 1));
}

// Settings controls on page `p`: four 38 px rows, 7 px apart (no title, for reliable touches).
// `forget` adds the Forget Transmitter button next to the close button.
void build_settings(lv_obj_t *p, lv_event_cb_t close_cb, const char *close_txt, bool forget) {
  bright_row(p, 0, 4, "DAY BRIGHTNESS");
  bright_row(p, 1, 49, "NIGHT BRIGHTNESS");

  lv_obj_t *b = txt(p, &lv_font_montserrat_16, FG, "BATTERY SHOWN AS");
  lv_obj_set_pos(b, 20, 104);
  lv_obj_t *bb = pill(p, 330, 94, 238, 38, "BOTH", PANEL, ACCENT, ev_batt, nullptr);
  set_batt_btn_lbl = lv_obj_get_child(bb, 0);

  pill(p, 20, 138, 120, 38, close_txt, PANEL, FG, close_cb, nullptr);
  if (forget) pill(p, 150, 138, 220, 38, "FORGET TRANSMITTER", 0x3A1414, RED, ev_forget, nullptr);
}

#ifdef HUD_DEV
void ev_set_open(lv_event_t *);
void ev_set_back(lv_event_t *);
#endif
#ifdef HUD_DEV
void ev_next(lv_event_t *) { if (cbs.next_diag) cbs.next_diag(); }
void ev_opt(lv_event_t *e) { if (cbs.opt_toggle) cbs.opt_toggle((int)(intptr_t)lv_event_get_user_data(e)); }
void ev_opt_open(lv_event_t *);
void ev_opt_back(lv_event_t *);
void ev_cap_open(lv_event_t *) { if (cbs.cap_open) cbs.cap_open(); }
void ev_cap_back(lv_event_t *) { if (cbs.cap_back) cbs.cap_back(); }
void ev_cap_mark(lv_event_t *e) { if (cbs.cap_mark) cbs.cap_mark((int)(intptr_t)lv_event_get_user_data(e)); }
void ev_cap_wifi(lv_event_t *) { if (cbs.cap_wifi) cbs.cap_wifi(); }
void ev_cap_clear(lv_event_t *) { if (cbs.cap_clear) cbs.cap_clear(); }
#endif

}  // namespace

void screens_init(const ScreenCallbacks &cb) {
  cbs = cb;
  v_pick = page();
  lv_obj_add_event_cb(v_pick, ev_pick_long, LV_EVENT_LONG_PRESSED, nullptr);
  txt(v_pick, &lv_font_montserrat_16, FG, "CHOOSE YOUR TRANSMITTER");
  lv_obj_set_pos(lv_obj_get_child(v_pick, -1), 20, 8);
  status_lbl = txt(v_pick, &lv_font_montserrat_12, MUT, "");
  lv_obj_set_width(status_lbl, 260);
  lv_obj_set_style_text_align(status_lbl, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_pos(status_lbl, 360, 12);

  list = lv_obj_create(v_pick);
  lv_obj_remove_style_all(list);
  lv_obj_set_pos(list, 20, 34);
  lv_obj_set_size(list, 600, 100);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(list, 4, 0);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);

  pill(v_pick, 20, 140, 150, 34, "RESCAN", PANEL, FG, ev_rescan, nullptr);
#ifdef HUD_DEV
  pill(v_pick, 180, 140, 190, 34, "DEMO DRIVE", PANEL, FG, ev_demo, nullptr);
#endif

  v_diag = page();
  diag_txt = txt(v_diag, &lv_font_montserrat_12, FG, "");
  lv_obj_set_pos(diag_txt, 14, 8);
  lv_obj_set_width(diag_txt, 612);
  lv_obj_set_style_text_line_space(diag_txt, -1, 0);
#ifndef HUD_DEV
  lv_obj_del(diag_txt);  // release: this page is the settings page
  diag_txt = nullptr;
  build_settings(v_diag, ev_close, "CLOSE", true);
#else
  pill(v_diag, 14, 140, 84, 34, "CLOSE", PANEL, FG, ev_close, nullptr);
  pill(v_diag, 106, 140, 76, 34, "NEXT", PANEL, FG, ev_next, nullptr);
  pill(v_diag, 190, 140, 84, 34, "DEMO", PANEL, FG, ev_demo, nullptr);
  pill(v_diag, 282, 140, 110, 34, "SETTINGS", PANEL, ACCENT, ev_set_open, nullptr);
  pill(v_diag, 400, 140, 120, 34, "FORGET", 0x3A1414, RED, ev_forget, nullptr);
  pill(v_diag, 528, 140, 98, 34, "CAPTURE", PANEL, ACCENT, ev_cap_open, nullptr);

  v_set = page();
  build_settings(v_set, ev_set_back, "BACK", false);
  pill(v_set, 150, 138, 150, 38, "OPTIONS", PANEL, ACCENT, ev_opt_open, nullptr);

  // Dev-only page for the options that release builds lock in at compile time.
  v_opt = page();
  for (int i = 0; i < 4; i++) {
    opt_lbl[i] = lv_obj_get_child(pill(v_opt, 20 + (i % 2) * 300, 14 + (i / 2) * 56, 280, 46, "", PANEL, ACCENT, ev_opt, (void *)(intptr_t)i), 0);
  }
  pill(v_opt, 20, 138, 120, 38, "BACK", PANEL, FG, ev_opt_back, nullptr);
  txt(v_opt, &lv_font_montserrat_12, MUT, "Release builds lock these in (see platformio.ini)");
  lv_obj_set_pos(lv_obj_get_child(v_opt, -1), 160, 150);

#ifdef HUD_DEV
  // Capture page: state buttons mark segments; Wi-Fi serves the recorded data to a phone.
  v_cap = page();
  cap_txt = txt(v_cap, &lv_font_montserrat_12, FG, "");
  lv_obj_set_pos(cap_txt, 14, 8);
  lv_obj_set_width(cap_txt, 612);
  lv_obj_set_style_text_line_space(cap_txt, 1, 0);
  static const char *const names[6] = {"PARKED", "MANUAL", "FSD ON", "LANE CHG", "TAKEOVER", "OTHER"};
  for (int i = 0; i < 6; i++) pill(v_cap, 14 + i * 102, 78, 96, 44, names[i], PANEL, FG, ev_cap_mark, (void *)(intptr_t)i);
  pill(v_cap, 14, 140, 110, 34, "BACK", PANEL, FG, ev_cap_back, nullptr);
  pill(v_cap, 134, 140, 130, 34, "WI-FI", PANEL, ACCENT, ev_cap_wifi, nullptr);
  pill(v_cap, 274, 140, 130, 34, "CLEAR", 0x3A1414, RED, ev_cap_clear, nullptr);
#endif
#endif  // HUD_DEV vs release settings page
}

void picker_show(bool on) {
  if (on) lv_obj_clear_flag(v_pick, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(v_pick, LV_OBJ_FLAG_HIDDEN);
}
bool picker_visible() { return !lv_obj_has_flag(v_pick, LV_OBJ_FLAG_HIDDEN); }

void picker_set_peers(const sources::BlePeer *peers, int n, const char *status) {
  if (strcmp(lv_label_get_text(status_lbl), status) != 0) lv_label_set_text(status_lbl, status);
  // Rebuild only when the set of devices changed (or every 4 s to refresh RSSI), keeping the scroll position.
  char s[512];
  int o = 0;
  for (int i = 0; i < n && o < (int)sizeof s - 20; i++) o += snprintf(s + o, sizeof s - o, "%s|", peers[i].addr);
  const uint32_t now = lv_tick_get();
  if (strcmp(s, sig) == 0 && now - last_rebuild < 4000) return;
  strlcpy(sig, s, sizeof sig);
  last_rebuild = now;
  const int sy = lv_obj_get_scroll_y(list);
  lv_obj_clean(list);
  if (n == 0) {
    lv_obj_t *e = txt(list, &lv_font_montserrat_16, MUT, "Scanning for nearby Bluetooth devices...");
    (void)e;
  }
  for (int i = 0; i < n; i++) {
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, 600, 40);
    lv_obj_set_style_radius(row, 12, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(PANEL), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(LINE), 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_add_event_cb(row, ev_row, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    lv_obj_t *nm = txt(row, &lv_font_montserrat_16, peers[i].name[0] ? FG : MUT, peers[i].name[0] ? peers[i].name : "(no name)");
    lv_obj_align(nm, LV_ALIGN_LEFT_MID, 14, 0);
    char r[48];
    snprintf(r, sizeof r, "%s   %d dBm", peers[i].addr, peers[i].rssi);
    lv_obj_t *rl = txt(row, &lv_font_montserrat_12, MUT, r);
    lv_obj_align(rl, LV_ALIGN_RIGHT_MID, -14, 0);
  }
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, sy, LV_ANIM_OFF);
}

void diag_show(bool on) {
  if (on) lv_obj_clear_flag(v_diag, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(v_diag, LV_OBJ_FLAG_HIDDEN);
}
bool diag_visible() { return !lv_obj_has_flag(v_diag, LV_OBJ_FLAG_HIDDEN); }

void settings_set_values(int day_pct, int night_pct, int batt_mode) {
  char b[12];
  snprintf(b, sizeof b, "%d%%", day_pct);
  lv_label_set_text(set_bright_lbl[0], b);
  snprintf(b, sizeof b, "%d%%", night_pct);
  lv_label_set_text(set_bright_lbl[1], b);
  lv_label_set_text(set_batt_btn_lbl, batt_mode == 0 ? "PERCENT" : batt_mode == 1 ? "MILES" : "BOTH");
  lv_obj_center(set_batt_btn_lbl);
}

#ifdef HUD_DEV
bool settings_visible() { return !lv_obj_has_flag(v_set, LV_OBJ_FLAG_HIDDEN); }
namespace {
void ev_set_open(lv_event_t *) { lv_obj_clear_flag(v_set, LV_OBJ_FLAG_HIDDEN); }
void ev_set_back(lv_event_t *) { lv_obj_add_flag(v_set, LV_OBJ_FLAG_HIDDEN); }
void ev_opt_open(lv_event_t *) { lv_obj_clear_flag(v_opt, LV_OBJ_FLAG_HIDDEN); }
void ev_opt_back(lv_event_t *) { lv_obj_add_flag(v_opt, LV_OBJ_FLAG_HIDDEN); }
}  // namespace

void options_set_values(bool kmh, bool km, bool euro_sign, bool flip) {
  const char *t[4] = {kmh ? "SPEED  KM/H" : "SPEED  MPH", km ? "DISTANCE  KM" : "DISTANCE  MILES",
                      euro_sign ? "SIGN  EUROPEAN" : "SIGN  US", flip ? "FLIP  180" : "FLIP  OFF"};
  for (int i = 0; i < 4; i++) {
    lv_label_set_text(opt_lbl[i], t[i]);
    lv_obj_center(opt_lbl[i]);
  }
}
#else
bool settings_visible() { return diag_visible(); }
void options_set_values(bool, bool, bool, bool) {}
#endif
#ifdef HUD_DEV
void cap_show(bool on) {
  if (on) lv_obj_clear_flag(v_cap, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(v_cap, LV_OBJ_FLAG_HIDDEN);
}
bool cap_visible() { return !lv_obj_has_flag(v_cap, LV_OBJ_FLAG_HIDDEN); }
void cap_set_text(const char *t) {
  if (strcmp(lv_label_get_text(cap_txt), t) != 0) lv_label_set_text(cap_txt, t);
}
#endif
void diag_set_text(const char *t) {
  if (!diag_txt) return;
  if (strcmp(lv_label_get_text(diag_txt), t) != 0) lv_label_set_text(diag_txt, t);
}

}  // namespace ui
