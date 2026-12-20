#pragma once
#include <stdint.h>

// Touch HAL for the CST3530 (Hynitron CST66xx family) at I2C 0x58. Own implementation.
namespace hal {

struct TouchPoint {
  bool down = false;
  uint16_t x = 0, y = 0;  // raw controller coordinates
};

bool touch_init();                 // reset pulse + I2C bring-up; false if the chip does not answer
bool touch_read(TouchPoint &tp);   // true if a fresh report was read; tp.down = finger present
void touch_register_lvgl();        // registers an LVGL pointer input device (landscape coordinates)
uint32_t touch_error_count();      // bad checksums / I2C failures since boot

}  // namespace hal
