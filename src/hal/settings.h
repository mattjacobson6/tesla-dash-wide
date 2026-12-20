#pragma once
#include <stdint.h>

// User preferences, kept in flash (NVS) so they survive power-off. Changed from the on-device settings page.
namespace hal {

struct Settings {
  uint8_t day_pct = 100;      // backlight level while the car's screen is in day mode (10..100)
  uint8_t night_pct = 40;    // backlight level while the car's screen is in night mode (10..100)
  uint8_t batt_mode = 2;      // battery readout: 0 = percent only, 1 = miles only, 2 = both (percent large, miles beside it)
};

Settings &settings();         // live values (read directly)
void settings_load();         // call once at boot
void settings_save();         // write the current values (call after a change)

}  // namespace hal
