#include "display.h"
#include <Arduino.h>
#include <lvgl.h>
#include "Arduino_GFX_Library.h"
#include "board_pins.h"
#include "core/options.h"

namespace hal {
namespace {

Arduino_DataBus *bus = new Arduino_ESP32QSPI(pins::lcd_cs, pins::lcd_sck, pins::lcd_d0, pins::lcd_d1,
                                             pins::lcd_d2, pins::lcd_d3);
Arduino_GFX *gfx = new Arduino_AXS15231B(bus, pins::lcd_rst, 0, false, PANEL_W, PANEL_H);

lv_disp_draw_buf_t draw_buf;
lv_disp_drv_t disp_drv;
constexpr int DRAW_LINES = 40;                       // LVGL partial-render buffer: 640 x 40 px
uint16_t *draw_mem = nullptr;                        // landscape pixels of the rect being flushed (internal RAM)
uint16_t *scratch = nullptr;                         // rotated copy of that rect (internal RAM)
FlushStats stats;

// Rotate a landscape rect (row-major, `src` stride = its own width) 90 deg CW into `scratch`
// (portrait window: width = rect height, height = rect width). landscape (x, y) -> portrait (179 - y, x)
void transpose_rect(const uint16_t *src, int x1, int y1, int x2, int y2) {
  const int lw = x2 - x1 + 1;  // landscape width = portrait height
  const int pw = y2 - y1 + 1;  // portrait width
  constexpr int BLOCK = 16;    // 16 px = 32 bytes of source per row
  for (int xb = 0; xb < lw; xb += BLOCK) {
    const int xe = min(xb + BLOCK, lw);
    for (int y = 0; y < pw; y++) {
      const uint16_t *s = src + y * lw + xb;
      uint16_t *d = scratch + xb * pw + (pw - 1 - y);
      for (int x = xb; x < xe; x++, s++, d += pw) *d = *s;
    }
  }
}

// Same, rotated 90 deg CCW (picture upside down): landscape (x, y) -> portrait (y, 639 - x).
void transpose_rect_flipped(const uint16_t *src, int x1, int y1, int x2, int y2) {
  const int lw = x2 - x1 + 1;
  const int pw = y2 - y1 + 1;
  constexpr int BLOCK = 16;
  for (int xb = 0; xb < lw; xb += BLOCK) {
    const int xe = min(xb + BLOCK, lw);
    for (int y = 0; y < pw; y++) {
      const uint16_t *s = src + y * lw + xb;
      uint16_t *d = scratch + (lw - 1 - xb) * pw + y;
      for (int x = xb; x < xe; x++, s++, d -= pw) *d = *s;
    }
  }
}

// Align redraw areas so panel windows start/end on even (portrait x) and 4-px (portrait y) boundaries.
void rounder_cb(lv_disp_drv_t *, lv_area_t *a) {
  a->x1 &= ~3;
  a->x2 |= 3;
  if (a->x2 > UI_W - 1) a->x2 = UI_W - 1;
  a->y1 &= ~1;
  a->y2 |= 1;
  if (a->y2 > UI_H - 1) a->y2 = UI_H - 1;
}

void flush_cb(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *px) {
  const uint32_t t0 = micros();
  const bool flip = core::options().flip;
  if (flip) transpose_rect_flipped(reinterpret_cast<const uint16_t *>(px), a->x1, a->y1, a->x2, a->y2);
  else transpose_rect(reinterpret_cast<const uint16_t *>(px), a->x1, a->y1, a->x2, a->y2);
  const uint32_t t1 = micros();
  const int w = a->y2 - a->y1 + 1, h = a->x2 - a->x1 + 1;
  if (flip) gfx->draw16bitRGBBitmap(a->y1, (PANEL_H - 1) - a->x2, scratch, w, h);
  else gfx->draw16bitRGBBitmap((PANEL_W - 1) - a->y2, a->x1, scratch, w, h);
  const uint32_t t2 = micros();
  if (stats.nrect < 6) { int16_t *r = stats.rect[stats.nrect++]; r[0]=a->x1; r[1]=a->y1; r[2]=a->x2; r[3]=a->y2; }
  stats.flushes++;
  stats.pixels += (uint32_t)w * h;
  stats.transpose_us += t1 - t0;
  stats.push_us += t2 - t1;
  if (t2 - t0 > stats.max_rect_us) stats.max_rect_us = t2 - t0;
  if (lv_disp_flush_is_last(drv)) stats.frames++;
  lv_disp_flush_ready(drv);
}

}  // namespace

namespace {
constexpr uint8_t BL_CH = 1;
constexpr uint32_t BL_STEP_MS = 25;  // one brightness step per 25 ms: a full 100 -> 40 fade takes 1.5 s
uint8_t bl_cur = 100, bl_target = 100;
uint32_t bl_last_ms = 0;
bool bl_pwm = false;  // false = pin driven as plain digital HIGH (the proven full-brightness path)

void bl_apply(uint8_t pct) {
  if (pct >= 100) {
    if (bl_pwm) ledcDetachPin(pins::backlight);
    bl_pwm = false;
    pinMode(pins::backlight, OUTPUT);
    digitalWrite(pins::backlight, HIGH);
    return;
  }
  if (!bl_pwm) {
    ledcSetup(BL_CH, 2000, 8);
    ledcAttachPin(pins::backlight, BL_CH);
    bl_pwm = true;
  }
  ledcWrite(BL_CH, (uint32_t)pct * pct * 255 / 10000);  // squared: eyes read duty non-linearly, so 40 looks about 40 %
}
}  // namespace

void backlight(bool on) {
  bl_target = bl_cur = on ? 100 : 0;
  if (on) {
    bl_apply(100);
  } else {
    if (bl_pwm) ledcDetachPin(pins::backlight);
    bl_pwm = false;
    pinMode(pins::backlight, OUTPUT);
    digitalWrite(pins::backlight, LOW);
  }
}

void backlight_set(uint8_t pct) { bl_target = pct > 100 ? 100 : pct; }

void backlight_tick(uint32_t now) {
  if (bl_cur == bl_target) {
    bl_last_ms = now;
    return;
  }
  const uint32_t steps = (now - bl_last_ms) / BL_STEP_MS;
  if (!steps) return;
  bl_last_ms += steps * BL_STEP_MS;
  const int diff = (int)bl_target - (int)bl_cur;
  const int move = (int)(steps > 100 ? 100 : steps);
  bl_cur = (uint8_t)(diff > 0 ? (diff < move ? bl_target : bl_cur + move) : (-diff < move ? bl_target : bl_cur - move));
  bl_apply(bl_cur);
}

bool display_init() {
  backlight(true);  // full brightness is plain digital HIGH; PWM is only used once the car reports dark mode
  if (!gfx->begin(8000000)) return false;  // 8 MHz QSPI: a conservative QSPI clock (the driver defaults to 32 MHz; untested here)
  gfx->fillScreen(BLACK);

  const size_t bytes = (size_t)UI_W * DRAW_LINES * sizeof(uint16_t);
  draw_mem = (uint16_t *)heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  scratch = (uint16_t *)heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!draw_mem || !scratch) return false;

  lv_disp_draw_buf_init(&draw_buf, draw_mem, nullptr, (uint32_t)UI_W * DRAW_LINES);
  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res = UI_W;
  disp_drv.ver_res = UI_H;
  disp_drv.flush_cb = flush_cb;
  disp_drv.rounder_cb = rounder_cb;
  disp_drv.draw_buf = &draw_buf;
  lv_disp_drv_register(&disp_drv);
  return true;
}

FlushStats display_take_stats() {
  FlushStats s = stats;
  stats = FlushStats{};
  return s;
}

}  // namespace hal
