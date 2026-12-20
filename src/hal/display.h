#pragma once
#include <stdint.h>

// Display HAL: AXS15231B (native portrait 180x640) presented to LVGL as a 640x180 landscape display.
// LVGL renders into a full-size PSRAM framebuffer (direct mode); each invalidated rectangle is
// transposed (rotated 90 deg CW) and pushed to the panel as a partial window.
namespace hal {

struct FlushStats {
  uint32_t flushes = 0;       // rectangles pushed
  uint32_t pixels = 0;        // pixels pushed
  uint32_t transpose_us = 0;  // total time rotating
  uint32_t push_us = 0;       // total time in the panel push call
  uint32_t max_rect_us = 0;   // slowest single rectangle (transpose + push)
  uint32_t frames = 0;        // LVGL refreshes (last-rect flushes)
  int16_t rect[6][4] = {};    // first rectangles seen this window: x1,y1,x2,y2
  uint8_t nrect = 0;
};

bool display_init();                 // panel + LVGL display driver; call once after lv_init()
FlushStats display_take_stats();     // snapshot and reset counters
void backlight(bool on);
void backlight_set(uint8_t pct);     // target brightness 0..100 (perceived); backlight_tick() fades toward it
void backlight_tick(uint32_t now);   // call regularly with millis()

}  // namespace hal
