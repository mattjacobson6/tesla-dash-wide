#include "hud.h"
#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include "board_pins.h"
#include "core/options.h"

LV_FONT_DECLARE(font_speed_140);
LV_FONT_DECLARE(font_num_112);
LV_FONT_DECLARE(font_num_96);
LV_FONT_DECLARE(font_num_64);
LV_FONT_DECLARE(font_num_44);

namespace ui {
using namespace core;
namespace {

// ---- palette (dark theme) ----
constexpr uint32_t FG = 0xF6F7F5, MUT = 0x9DA3A1, DIM = 0x2A2F31, GREEN = 0x7CF046, REGEN = 0x24DF74,
                   BLUE = 0x3E6AE1, AMBER = 0xFFC933, RED = 0xF04747;
// Edge glows are drawn pre-blended on black (screen background is always black in the dark theme).
constexpr uint32_t GLOW_GREEN = 0x207D4C, GLOW_YELLOW = 0x8C6E1C, GLOW_RED = 0xA83232;

// ---- widget helpers ----
lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, uint32_t c, int radius = 0) {
  lv_obj_t *o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  return o;
}

lv_obj_t *group(lv_obj_t *p) {  // transparent full-screen container
  lv_obj_t *o = box(p, 0, 0, UI_W, UI_H, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
  return o;
}

lv_obj_t *outline(lv_obj_t *p, uint32_t c, int w) {
  lv_obj_t *o = group(p);
  lv_obj_set_style_border_width(o, w, 0);
  lv_obj_set_style_border_color(o, lv_color_hex(c), 0);
  return o;
}

lv_obj_t *label(lv_obj_t *p, const lv_font_t *f, uint32_t c, const char *s = "") {
  lv_obj_t *l = lv_label_create(p);
  lv_label_set_text(l, s);
  lv_obj_set_style_text_font(l, f, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(c), 0);
  return l;
}

lv_obj_t *centered(lv_obj_t *l, int x, int y, int w) {  // fixed-width, centred text
  lv_obj_set_width(l, w);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(l, x, y);
  return l;
}

lv_obj_t *row(lv_obj_t *p, int x, int y, int w = LV_SIZE_CONTENT) {  // baseline-ish flex row
  lv_obj_t *r = lv_obj_create(p);
  lv_obj_remove_style_all(r);
  lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(r, w, LV_SIZE_CONTENT);
  lv_obj_set_pos(r, x, y);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, w == LV_SIZE_CONTENT ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END,
                        LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(r, 8, 0);
  return r;
}

void set_text(lv_obj_t *l, const char *s) {
  if (strcmp(lv_label_get_text(l), s) != 0) lv_label_set_text(l, s);
}
void set_textf(lv_obj_t *l, const char *fmt, int v) {  // fmt contains one "%d"; v < 0 shows "--" instead
  char b[24];
  if (v < 0) {
    const char *d = strstr(fmt, "%d");
    int n = d ? snprintf(b, sizeof b, "%.*s--", (int)(d - fmt), fmt) : 0;
    if (d) snprintf(b + n, sizeof b - n, d + 2, 0);  // remainder may contain "%%"
    else snprintf(b, sizeof b, "--");
  } else {
    snprintf(b, sizeof b, fmt, v);
  }
  set_text(l, b);
}
void show(lv_obj_t *o, bool on) {
  if (on == lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
    if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  }
}
void set_w(lv_obj_t *o, int w) {
  if (lv_obj_get_width(o) != w) lv_obj_set_width(o, w);
}

// Filled convex triangles drawn from an LVGL draw event (used for the bolt and hazard stripes).
void tri(lv_draw_ctx_t *ctx, const lv_draw_rect_dsc_t *d, int ox, int oy, int x1, int y1, int x2, int y2, int x3, int y3) {
  lv_point_t p[3] = {{(lv_coord_t)(ox + x1), (lv_coord_t)(oy + y1)},
                     {(lv_coord_t)(ox + x2), (lv_coord_t)(oy + y2)},
                     {(lv_coord_t)(ox + x3), (lv_coord_t)(oy + y3)}};
  lv_draw_polygon(ctx, d, p, 3);
}

void stripe_draw(lv_event_t *e) {
  lv_obj_t *o = lv_event_get_target(e);
  lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
  lv_area_t a;
  lv_obj_get_coords(o, &a);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = lv_color_white();
  const int h = 22;
  for (int x0 = 0; x0 < UI_W + h; x0 += 24) {  // 135-degree hazard stripes, 12 px on / 12 px off
    tri(ctx, &d, a.x1, a.y1, x0, 0, x0 + 12, 0, x0 - 10, h);
    tri(ctx, &d, a.x1, a.y1, x0 + 12, 0, x0 - 10, h, x0 - 22, h);
  }
}

// ---- widgets ----
lv_obj_t *scr;
lv_obj_t *chev_l, *chev_r, *fsd_frame, *chg_frame, *caption;
lv_obj_t *v_drive, *v_rev, *v_park, *v_chg, *v_stale;

struct Power { lv_obj_t *fill; };
// drive
lv_obj_t *d_pct, *d_mi, *d_unit, *d_bar, *d_speed, *d_spd_unit, *d_sign, *d_limit, *d_sign_eu, *d_limit_eu, *d_cruise, *d_cruise_n, *d_pw;
int batt_mode = 2;  // setting: 0 = percent only, 1 = miles only, 2 = both
// reverse
lv_obj_t *r_speed, *r_spd_unit, *r_pct, *r_mi;
// park
lv_obj_t *p_pct, *p_mi, *p_unit, *p_gap, *p_bar;
// charging
lv_obj_t *c_pct, *c_kw, *c_bar;
// stale
lv_obj_t *s_pct, *s_msg;

Cue cue_l = Cue::None, cue_r = Cue::None;

// ---- edge cues: signal / blind-spot glows (left, right) and a brake glow (bottom), added together ----
struct CueState { Cue l = Cue::None, r = Cue::None; bool brake = false; } cues;
lv_obj_t *cue_layer;

uint32_t scale_col(uint32_t c, int f256) {  // c * f/256 per channel
  const uint32_t r = ((c >> 16) & 0xFF) * f256 >> 8, g = ((c >> 8) & 0xFF) * f256 >> 8, b = (c & 0xFF) * f256 >> 8;
  return (r << 16) | (g << 8) | b;
}
uint32_t add_col(uint32_t a, uint32_t b) {
  uint32_t r = ((a >> 16) & 0xFF) + ((b >> 16) & 0xFF), g = ((a >> 8) & 0xFF) + ((b >> 8) & 0xFF), bl = (a & 0xFF) + (b & 0xFF);
  if (r > 255) r = 255;
  if (g > 255) g = 255;
  if (bl > 255) bl = 255;
  return (r << 16) | (g << 8) | bl;
}
uint32_t cue_col(Cue c) { return c == Cue::Green ? GLOW_GREEN : c == Cue::Yellow ? GLOW_YELLOW : GLOW_RED; }

void cue_draw(lv_event_t *e) {
  lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  auto fill = [&](int x, int y, int w, int h, uint32_t col) {
    if (col == 0) return;
    d.bg_color = lv_color_hex(col);
    lv_area_t a = {(lv_coord_t)x, (lv_coord_t)y, (lv_coord_t)(x + w - 1), (lv_coord_t)(y + h - 1)};
    lv_draw_rect(ctx, &d, &a);
  };
  constexpr int GW = 90, CW = 3;       // glow width, column width
  constexpr int BH = 46, RH = 4;       // brake band height, row height
  constexpr uint32_t BRAKE = 0x9E2E2E;
  auto brake_at = [&](int y) -> uint32_t {  // brake colour at row y (0 above the band)
    if (!cues.brake || y < UI_H - BH) return 0;
    return scale_col(BRAKE, (y - (UI_H - BH) + RH) * 256 / BH);
  };
  // Middle: brake only.
  if (cues.brake)
    for (int y = UI_H - BH; y < UI_H; y += RH) fill(GW, y, UI_W - 2 * GW, RH, brake_at(y));
  // Sides.
  for (int side = 0; side < 2; side++) {
    const Cue c = side == 0 ? cues.l : cues.r;
    for (int i = 0; i < GW / CW; i++) {
      const int off = i * CW;  // distance from the screen edge
      const int x = side == 0 ? off : UI_W - off - CW;
      const uint32_t g = c == Cue::None ? 0 : scale_col(cue_col(c), (GW - off) * 256 / GW);
      if (g) fill(x, 0, CW, cues.brake ? UI_H - BH : UI_H, g);
      if (cues.brake)
        for (int y = UI_H - BH; y < UI_H; y += RH) fill(x, y, CW, RH, add_col(g, brake_at(y)));
    }
  }
}

void set_cues(Cue l, Cue r, bool brake) {
  if (cues.l == l && cues.r == r && cues.brake == brake) return;
  // Invalidate only what changed, so each flush is one small rectangle (no visible top-to-bottom sweep).
  const bool bl = cues.l != l, br = cues.r != r, bb = cues.brake != brake;
  cues.l = l;
  cues.r = r;
  cues.brake = brake;
  auto inv = [](int x1, int y1, int x2, int y2) {
    lv_area_t a = {(lv_coord_t)x1, (lv_coord_t)y1, (lv_coord_t)x2, (lv_coord_t)y2};
    lv_obj_invalidate_area(cue_layer, &a);
  };
  if (bl || bb) inv(0, 0, 89, UI_H - 1);
  if (br || bb) inv(UI_W - 90, 0, UI_W - 1, UI_H - 1);
  if (bb) inv(90, UI_H - 46, UI_W - 91, UI_H - 1);
}

void apply_chev(lv_obj_t *chev, Cue c) {
  const bool arrows = c == Cue::Green || c == Cue::Red;  // chevrons accompany a signal, not a bare blind spot
  if (arrows) lv_obj_set_style_text_color(chev, lv_color_hex(c == Cue::Red ? RED : 0x35D07F), 0);
  show(chev, arrows);
}

lv_obj_t *make_chev(bool left) {
  lv_obj_t *c = label(scr, &lv_font_montserrat_28, 0x35D07F, left ? LV_SYMBOL_LEFT LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT LV_SYMBOL_RIGHT);
  lv_obj_set_style_text_letter_space(c, -4, 0);
  if (left) lv_obj_set_pos(c, 10, 74);
  else lv_obj_align(c, LV_ALIGN_TOP_RIGHT, -10, 74);
  lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
  return c;
}

void build_drive() {
  v_drive = group(scr);
  lv_obj_t *r = row(v_drive, 62, 62);
  d_pct = label(r, &font_num_44, FG, "72");
  d_unit = label(r, &lv_font_montserrat_16, MUT, "%");
  d_mi = label(r, &lv_font_montserrat_16, MUT, "182 mi");
  box(v_drive, 62, 118, 140, 8, DIM, 4);
  d_bar = box(v_drive, 62, 118, 100, 8, GREEN, 4);

  // The digits start ~6 px below the label top; y = 30 keeps them clear of the 14 px hands-on border and the top edge.
  d_speed = centered(label(v_drive, &font_speed_140, FG, "0"), 150, 30, 340);
  d_spd_unit = centered(label(v_drive, &lv_font_montserrat_12, MUT, "MPH"), 190, 144, 260);
  lv_obj_set_style_text_letter_space(d_spd_unit, 4, 0);

  box(v_drive, 200, 162, 240, 6, DIM, 3);
  box(v_drive, 319, 159, 2, 12, MUT);
  d_pw = box(v_drive, 320, 162, 1, 6, FG, 3);

  // US regulatory sign: the number sits right under the words, not at the bottom. y = 20 clears the 14 px hands-on border.
  d_sign = box(v_drive, 524, 20, 60, 64, 0xFFFFFF, 7);
  lv_obj_set_style_border_width(d_sign, 2, 0);
  lv_obj_set_style_border_color(d_sign, lv_color_hex(0x111111), 0);
  lv_obj_t *t = label(d_sign, &lv_font_montserrat_12, 0x111111, "SPEED\nLIMIT");
  lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_line_space(t, -2, 0);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 1);
  d_limit = label(d_sign, &lv_font_montserrat_28, 0x111111, "35");
  lv_obj_align(d_limit, LV_ALIGN_TOP_MID, 0, 28);  // digits centred between the bottom of "LIMIT" and the bottom of the sign

  // European regulatory sign (build option): white disc, red ring, black number.
  d_sign_eu = box(v_drive, 523, 21, 62, 62, 0xFFFFFF, LV_RADIUS_CIRCLE);
  lv_obj_set_style_border_width(d_sign_eu, 7, 0);
  lv_obj_set_style_border_color(d_sign_eu, lv_color_hex(0xD8231B), 0);
  d_limit_eu = label(d_sign_eu, &lv_font_montserrat_28, 0x111111, "50");
  lv_obj_center(d_limit_eu);

  d_cruise = box(v_drive, 456, 22, 56, 50, 0, 10);
  lv_obj_set_style_bg_opa(d_cruise, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(d_cruise, 2, 0);
  lv_obj_set_style_border_color(d_cruise, lv_color_hex(MUT), 0);
  d_cruise_n = label(d_cruise, &lv_font_montserrat_20, FG, "65");
  lv_obj_align(d_cruise_n, LV_ALIGN_TOP_MID, 0, 4);
  lv_obj_t *set = label(d_cruise, &lv_font_montserrat_12, MUT, "SET");
  lv_obj_align(set, LV_ALIGN_BOTTOM_MID, 0, -3);
}

// ---- FSD hands-on request: the normal drive view stays, and a thick blue border flashes around the screen ----
lv_obj_t *nag_border;
constexpr int NAG_W = 14;  // border thickness
bool nag_phase = false;

void nag_draw(lv_event_t *e) {
  if (!nag_phase) return;
  lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = lv_color_hex(BLUE);
  constexpr int W = NAG_W;
  const lv_area_t strips[4] = {{0, 0, UI_W - 1, W - 1}, {0, UI_H - W, UI_W - 1, UI_H - 1}, {0, W, W - 1, UI_H - W - 1},
                               {UI_W - W, W, UI_W - 1, UI_H - W - 1}};
  for (const lv_area_t &a : strips) lv_draw_rect(ctx, &d, &a);
}

void build_nag() {
  nag_border = group(scr);
  lv_obj_add_event_cb(nag_border, nag_draw, LV_EVENT_DRAW_MAIN_END, nullptr);
  lv_obj_add_flag(nag_border, LV_OBJ_FLAG_HIDDEN);
}

void nag_flash(int level) {  // flip the border phase and redraw only the four strips (small flushes, no visible sweep)
  const uint32_t period = level > 1 ? 220 : 450;
  const bool ph = (lv_tick_get() / period) & 1;
  if (ph == nag_phase) return;
  nag_phase = ph;
  constexpr int W = NAG_W;
  const lv_area_t strips[4] = {{0, 0, UI_W - 1, W - 1}, {0, UI_H - W, UI_W - 1, UI_H - 1}, {0, W, W - 1, UI_H - W - 1},
                               {UI_W - W, W, UI_W - 1, UI_H - W - 1}};
  for (const lv_area_t &a : strips) lv_obj_invalidate_area(nag_border, &a);
}

void build_reverse() {
  v_rev = group(scr);
  outline(v_rev, 0xFFFFFF, 4);
  lv_obj_t *st = box(v_rev, 0, 0, UI_W, 22, 0x000000);
  lv_obj_add_event_cb(st, stripe_draw, LV_EVENT_DRAW_MAIN_END, nullptr);
  lv_obj_t *pill = label(v_rev, &lv_font_montserrat_12, 0xFFFFFF, "REVERSE");
  lv_obj_set_style_text_letter_space(pill, 5, 0);
  lv_obj_set_style_bg_color(pill, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_hor(pill, 14, 0);
  lv_obj_set_style_pad_ver(pill, 2, 0);
  lv_obj_set_style_radius(pill, 9, 0);
  lv_obj_align(pill, LV_ALIGN_TOP_MID, 0, 2);

  lv_obj_t *tile = box(v_rev, 38, 42, 96, 96, 0xFFFFFF, 20);
  lv_obj_t *R = label(tile, &font_num_96, 0x0B0B0B, "R");
  lv_obj_center(R);
  r_speed = centered(label(v_rev, &font_speed_140, FG, "0"), 150, 38, 340);
  r_spd_unit = centered(label(v_rev, &lv_font_montserrat_12, MUT, "MPH"), 190, 150, 260);
  lv_obj_set_style_text_letter_space(r_spd_unit, 4, 0);

  r_pct = label(v_rev, &lv_font_montserrat_28, FG, "72%");
  lv_obj_set_width(r_pct, 120);
  lv_obj_set_style_text_align(r_pct, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_pos(r_pct, 480, 62);
  r_mi = label(v_rev, &lv_font_montserrat_12, MUT, "182 MI");
  lv_obj_set_width(r_mi, 120);
  lv_obj_set_style_text_align(r_mi, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_set_pos(r_mi, 480, 98);
}

void build_park() {
  v_park = group(scr);
  lv_obj_t *st = centered(label(v_park, &lv_font_montserrat_12, MUT, "PARKED"), 0, 12, UI_W);
  lv_obj_set_style_text_letter_space(st, 6, 0);
  lv_obj_t *r = row(v_park, 0, 38, UI_W);
  lv_obj_set_style_pad_column(r, 10, 0);
  p_pct = label(r, &font_num_112, FG, "72");
  p_unit = label(r, &lv_font_montserrat_28, MUT, "%");
  p_gap = box(r, 0, 0, 26, 1, 0);
  lv_obj_set_style_bg_opa(p_gap, LV_OPA_TRANSP, 0);
  p_mi = label(r, &lv_font_montserrat_28, MUT, "182 mi");
  box(v_park, 46, 154, 548, 10, DIM);
  p_bar = box(v_park, 46, 154, 300, 10, GREEN);
}

void build_charging() {
  v_chg = group(scr);
  lv_obj_t *r = row(v_chg, 0, 26, UI_W);  // 12 px lower than before: the big % was crowding the top of the green frame
  lv_obj_set_style_pad_column(r, 8, 0);
  c_pct = label(r, &font_num_112, GREEN, "72");
  label(r, &lv_font_montserrat_28, GREEN, "%");
  lv_obj_t *sp = box(r, 0, 0, 70, 1, 0);
  lv_obj_set_style_bg_opa(sp, LV_OPA_TRANSP, 0);
  c_kw = label(r, &font_num_64, FG, "11.2");
  label(r, &lv_font_montserrat_28, MUT, "kW");
  lv_obj_t *cg = centered(label(v_chg, &lv_font_montserrat_16, GREEN, "CHARGING"), 0, 120, UI_W);
  lv_obj_set_style_text_letter_space(cg, 5, 0);
  box(v_chg, 44, 146, 552, 16, DIM);
  c_bar = box(v_chg, 44, 146, 300, 16, GREEN);
}

void build_stale() {
  v_stale = group(scr);
  centered(label(v_stale, &font_speed_140, DIM, "- -"), 150, 30, 340);
  lv_obj_t *r = row(v_stale, 40, 70);
  lv_obj_set_style_opa(r, LV_OPA_40, 0);
  s_pct = label(r, &font_num_44, FG, "72");
  label(r, &lv_font_montserrat_16, MUT, "%");
  s_msg = centered(label(v_stale, &lv_font_montserrat_16, AMBER, "NO TELEMETRY"), 0, 138, UI_W);
  lv_obj_set_style_text_letter_space(s_msg, 3, 0);
}

int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// Battery bar colour: green normally, amber at 20 % or less, red at 10 % or less (unknown stays green).
void set_bar_colour(lv_obj_t *bar, uint32_t &last, int pct) {
  const uint32_t c = pct < 0 ? GREEN : pct <= 10 ? RED : pct <= 20 ? AMBER : GREEN;
  if (c == last) return;
  last = c;
  lv_obj_set_style_bg_color(bar, lv_color_hex(c), 0);
}
uint32_t d_bar_col = GREEN, p_bar_col = GREEN;

void set_fill(lv_obj_t *fill, int full_w, int pct) {
  set_w(fill, clampi(full_w * clampi(pct, 0, 100) / 100, 0, full_w));
}

}  // namespace

void hud_init() {
  scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

  cue_layer = group(scr);
  lv_obj_add_event_cb(cue_layer, cue_draw, LV_EVENT_DRAW_MAIN_END, nullptr);

  build_drive();
  build_reverse();
  build_park();
  build_charging();
  build_stale();
  build_nag();

  chev_l = make_chev(true);
  chev_r = make_chev(false);
  fsd_frame = outline(scr, BLUE, 4);
  chg_frame = outline(scr, GREEN, 4);
  lv_obj_add_flag(fsd_frame, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_flag(chg_frame, LV_OBJ_FLAG_HIDDEN);

  caption = label(scr, &lv_font_montserrat_12, 0x4A5053, "");
  lv_obj_set_pos(caption, 8, 164);
}

void hud_set_battery_mode(int mode) { batt_mode = mode < 0 || mode > 2 ? 2 : mode; }  // takes effect on the next hud_update

void hud_set_caption(const char *text) { set_text(caption, text); }
void hud_set_stale_text(const char *text) { set_text(s_msg, text); }

void hud_update(const Telemetry &t) {
  const Mode m = mode_of(t);
  const Options &opt = options();
  const char *dist_unit = opt.km ? "km" : "mi";
  const char *dist_fmt = opt.km ? "%d km" : "%d mi";
  const char *dist_fmt_caps = opt.km ? "%d KM" : "%d MI";
  set_text(d_spd_unit, opt.kmh ? "KM/H" : "MPH");
  set_text(r_spd_unit, opt.kmh ? "KM/H" : "MPH");
  const bool nag_on = m == Mode::Drive && t.nag > 0;
  show(v_drive, m == Mode::Drive);
  show(nag_border, nag_on);
  if (nag_on) nag_flash(t.nag);
  show(v_rev, m == Mode::Reverse);
  show(v_park, m == Mode::Park);
  show(v_chg, m == Mode::Charging);
  show(v_stale, m == Mode::Stale);
  show(fsd_frame, m == Mode::Drive && t.fsd);
  show(chg_frame, m == Mode::Charging);

  const bool cues_on = m == Mode::Drive || m == Mode::Reverse;
  const Cue cl = cues_on ? cue_of(t.sig_l, t.bsi_l) : Cue::None;
  const Cue cr = cues_on ? cue_of(t.sig_r, t.bsi_r) : Cue::None;
  set_cues(cl, cr, cues_on && t.brake);
  apply_chev(chev_l, cl);
  apply_chev(chev_r, cr);

  switch (m) {
    case Mode::Drive: {
      set_textf(d_speed, "%d", t.speed);
      set_textf(d_pct, "%d", batt_mode == 1 ? t.range : t.battery_pct);
      set_text(d_unit, batt_mode == 1 ? dist_unit : "%");
      show(d_mi, batt_mode == 2);
      if (batt_mode == 2) set_textf(d_mi, dist_fmt, t.range);
      set_fill(d_bar, 140, t.battery_pct);
      set_bar_colour(d_bar, d_bar_col, t.battery_pct);
      // Power bar: right = draw (white), left = regen (green). Full scale 150 kW draw / 60 kW regen.
      const int w = t.power_kw >= 0 ? clampi((int)(t.power_kw / 150.0f * 120), 0, 120)
                                    : clampi((int)(-t.power_kw / 60.0f * 120), 0, 120);
      show(d_pw, w > 0);
      if (w > 0) {
        set_w(d_pw, w);
        lv_obj_set_x(d_pw, t.power_kw >= 0 ? 320 : 320 - w);
        lv_obj_set_style_bg_color(d_pw, lv_color_hex(t.power_kw >= 0 ? FG : REGEN), 0);
      }
      show(d_sign, t.limit > 0 && !opt.euro_sign);
      show(d_sign_eu, t.limit > 0 && opt.euro_sign);
      if (t.limit > 0) {
        set_textf(d_limit, "%d", t.limit);
        set_textf(d_limit_eu, "%d", t.limit);
        static bool big = false, init = false;  // 3-digit limits (km/h) need the smaller font to fit the ring
        if (!init || big != (t.limit >= 100)) {
          init = true;
          big = t.limit >= 100;
          lv_obj_set_style_text_font(d_limit_eu, big ? &lv_font_montserrat_20 : &lv_font_montserrat_28, 0);
        }
      }
      show(d_cruise, t.cruise > 0);
      if (t.cruise > 0) set_textf(d_cruise_n, "%d", t.cruise);
      break;
    }
    case Mode::Reverse:
      set_textf(r_speed, "%d", t.speed);
      if (batt_mode == 1) set_textf(r_pct, dist_fmt, t.range);
      else set_textf(r_pct, "%d%%", t.battery_pct);
      show(r_mi, batt_mode == 2);
      if (batt_mode == 2) set_textf(r_mi, dist_fmt_caps, t.range);
      break;
    case Mode::Park:
      set_textf(p_pct, "%d", batt_mode == 1 ? t.range : t.battery_pct);
      set_text(p_unit, batt_mode == 1 ? dist_unit : "%");
      show(p_gap, batt_mode == 2);
      show(p_mi, batt_mode == 2);
      if (batt_mode == 2) set_textf(p_mi, dist_fmt, t.range);
      set_fill(p_bar, 548, t.battery_pct);
      set_bar_colour(p_bar, p_bar_col, t.battery_pct);
      break;
    case Mode::Charging: {
      set_textf(c_pct, "%d", t.battery_pct);
      const float kw = -t.power_kw;
      char b[16];
      snprintf(b, sizeof b, "%.1f", kw < 0 ? 0.0f : kw);
      set_text(c_kw, b);
      set_fill(c_bar, 552, t.battery_pct);
      break;
    }
    case Mode::Stale:
      set_textf(s_pct, "%d", t.battery_pct);
      break;
  }
}

}  // namespace ui
