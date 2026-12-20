#pragma once
#include <stdint.h>

// Source-independent vehicle state shown by the HUD. Pure C++ (no Arduino/LVGL) so it can be unit-tested
// on the desktop. Units are US: mph, miles. Sources (demo, BLE FF02) fill this in; the UI only reads it.
namespace core {

enum class Signal : uint8_t { Off = 0, OnDark = 1, OnLit = 2 };  // flasher: on, current phase dark/lit
enum class Mode : uint8_t { Stale, Park, Drive, Reverse, Charging };

struct Telemetry {
  bool fresh = false;      // false = no recent data (stale / disconnected)
  char gear = 'P';         // 'P' 'R' 'N' 'D'
  bool charging = false;
  int speed = 0;       // in the display unit: km/h if options().kmh, else mph
  int battery_pct = 0;
  int range = 0;       // km if options().km, else miles
  int limit = 0;       // 0 = unknown / none
  int cruise = 0;      // 0 = cruise not set
  float power_kw = 0;      // + driving draw, - regen or charging
  bool fsd = false;
  uint8_t nag = 0;         // FSD hands-on request: 0 none, 1 warning (visual), 2 urgent (chime / slowing)
  bool brake = false;
  uint8_t display = 0;     // the car's screen mode: 0 unknown, 1 day, 2 night
  Signal sig_l = Signal::Off, sig_r = Signal::Off;
  bool bsi_l = false, bsi_r = false;  // blind-spot occupied
};

inline Mode mode_of(const Telemetry &t) {
  if (!t.fresh) return Mode::Stale;
  if (t.charging) return Mode::Charging;
  if (t.gear == 'R') return Mode::Reverse;
  if (t.gear == 'P') return Mode::Park;
  return Mode::Drive;  // D and N
}

// Per-side edge cue. Red = signalling toward an occupied blind spot (steady), green = signal only (drawn only in the
// lit flasher phase, so it blinks with the real indicator). A blind spot occupied with no signal shows nothing.
enum class Cue : uint8_t { None, Green, Yellow, Red };
inline Cue cue_of(Signal sig, bool bsi) {
  if (bsi && sig != Signal::Off) return Cue::Red;
  if (sig == Signal::OnLit) return Cue::Green;
  return Cue::None;
}

}  // namespace core
