#pragma once
#include <stddef.h>
#include <stdint.h>
#include "telemetry.h"

// Decoder for the ScreenMate FF02 BLE telemetry stream: a notification is N x 10-byte frames, each a
// little-endian u16 CAN id followed by an 8-byte Tesla CAN payload (LSB-first bit numbering).
// Pure C++ (no Arduino/LVGL). Field mappings are listed in docs/protocol.md;
// the 0x1399 (assist / blind spot / limit) and 0x12B9 (cruise) mappings are NOT yet confirmed in a car.
namespace core {

struct Ff02State {
  // "Decoded" flags: a field that was never seen is never shown as a real zero.
  enum Field : uint32_t {
    F_SPEED = 1u << 0, F_BATTERY = 1u << 1, F_RANGE = 1u << 2, F_GEAR = 1u << 3, F_POWER = 1u << 4,
    F_TURN = 1u << 5, F_BLIND_L = 1u << 6, F_BLIND_R = 1u << 7, F_LIMIT = 1u << 8, F_ASSIST = 1u << 9,
    F_BRAKE = 1u << 10, F_CRUISE = 1u << 11, F_DIST_UNIT = 1u << 12, F_SPEED_UNIT = 1u << 13,
    F_DISPLAY = 1u << 14,
  };
  uint32_t decoded = 0;

  float speed_kph = 0;          // |vehicle speed|
  bool speed_metric = false;    // car UI unit: true = km/h
  bool have_ui_speed = false;   // paired UI speed present and agreeing with vehicle speed
  uint16_t ui_speed_raw = 0;    // UI speed in the UI unit
  int battery_pct = -1;         // displayed %, -1 = unknown
  int soc_033a = -1;            // diagnostics: integer SOC from 0x033A bits 20..26
  int soc_292_tenths = -1;      // diagnostics: SOC x10 from 0x0292 bits 10..19 (legacy, fractional)
  int soc_292_min = -1, soc_292_max = -1, soc_292_ave = -1;  // diagnostics: other 0x0292 SOC fields (x10): bits 0..9, 20..29, 30..39
  int range_raw_mi = -1;        // rated range in miles as sent, -1 = unknown
  int range_km = -1;            // same, converted (as the ScreenMate HUD reports it)
  bool dist_km = false;
  int limit_kph = 0;            // raw value x 5, in the UNIT THE CAR DISPLAYS (kph or mph) - see speed_metric
  char gear = 0;                // 'P' 'R' 'N' 'D', 0 = unknown
  float power_kw = 0;           // + draw, - regen/charge
  float power_norm = 0;         // kW / 100 clamped to +-1
  bool turn_l = false, turn_r = false, lit_l = false, lit_r = false;
  bool blind_l = false, blind_r = false;
  bool autosteer = false;
  uint8_t hands = 0;            // DAS_autopilotHandsOnState (0x1399 bits 42..45): 3 = visual warning, 4-7/9 = chime, slowing, struck out
  bool cruise_active = false;
  float cruise_kph = 0;
  bool braking = false;
  bool display_dark = false;    // the car's touchscreen is in night mode (0x03DF bit 22, per the ScreenMate HUD notes)

  bool decoded_has(Field f) const { return (decoded & f) != 0; }
};

// Per-ID census of everything the transmitter sends (for diagnosing unconfirmed mappings).
struct IdCensus {
  uint16_t id = 0;
  uint32_t count = 0;
  uint8_t last[8] = {};
  uint8_t any_one[8] = {};   // OR of all payloads seen
  uint8_t any_zero[8] = {};  // OR of all inverted payloads: bit set = that bit was 0 at least once
};

class Ff02Decoder {
 public:
  // Returns true if any frame changed the state. Packets whose length is not a multiple of 10 are dropped whole.
  bool consume(const uint8_t *packet, size_t size, uint32_t now_ms);
  const Ff02State &state() const { return s_; }
  uint32_t last_update_ms() const { return last_update_ms_; }
  uint32_t frames() const { return frames_; }
  uint32_t dropped_packets() const { return dropped_; }
  void reset();
  #ifdef HUD_DEV
  static constexpr int CENSUS_MAX = 512;
#else
  static constexpr int CENSUS_MAX = 1;  // release build: no per-ID census
#endif
  uint32_t census_dropped() const { return census_dropped_; }  // frames whose ID did not fit in the table
  int census_count() const { return ncensus_; }
  const IdCensus &census(int i) const { return census_[i]; }
  const IdCensus *find(uint16_t id) const;

 private:
  bool decode(uint16_t id, const uint8_t *p, uint32_t now);
  void set_brake(int source, bool on);
  Ff02State s_;
  bool soc_seen_from_033a_ = false;
  bool brakes_[3] = {false, false, false};
  uint32_t last_update_ms_ = 0, frames_ = 0, dropped_ = 0;
  IdCensus census_[CENSUS_MAX];
  int ncensus_ = 0;
  uint32_t census_dropped_ = 0;
  void note(uint16_t id, const uint8_t *p);
};

// Convert decoded protocol values to the US-unit view model. `fresh` is decided by the caller (link + age).
Telemetry to_telemetry(const Ff02State &s, bool fresh);

}  // namespace core
