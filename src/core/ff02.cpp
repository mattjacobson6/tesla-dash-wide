#include "ff02.h"
#include "options.h"
#include <math.h>

namespace core {
namespace {

constexpr float KPH_PER_MPH = 1.609344f;

uint32_t bits(const uint8_t *p, unsigned start, unsigned len) {
  uint32_t r = 0;
  for (unsigned i = 0; i < len; i++) r |= (uint32_t)((p[(start + i) / 8] >> ((start + i) % 8)) & 1) << i;
  return r;
}

}  // namespace

void Ff02Decoder::note(uint16_t id, const uint8_t *p) {
#ifndef HUD_DEV
  (void)id;
  (void)p;
  return;  // release build keeps no per-ID census
#else
  IdCensus *c = nullptr;
  for (int i = 0; i < ncensus_; i++) if (census_[i].id == id) { c = &census_[i]; break; }
  if (!c) {
    if (ncensus_ >= CENSUS_MAX) { census_dropped_++; return; }
    c = &census_[ncensus_++];
    *c = IdCensus();
    c->id = id;
  }
  c->count++;
  for (int i = 0; i < 8; i++) {
    c->last[i] = p[i];
    c->any_one[i] |= p[i];
    c->any_zero[i] |= (uint8_t)~p[i];
  }
#endif
}

const IdCensus *Ff02Decoder::find(uint16_t id) const {
  for (int i = 0; i < ncensus_; i++) if (census_[i].id == id) return &census_[i];
  return nullptr;
}

void Ff02Decoder::reset() {  // field by field: a temporary decoder would put the whole census on the stack
  s_ = Ff02State();
  soc_seen_from_033a_ = false;
  brakes_[0] = brakes_[1] = brakes_[2] = false;
  last_update_ms_ = frames_ = dropped_ = 0;
  ncensus_ = 0;
  census_dropped_ = 0;
}

bool Ff02Decoder::consume(const uint8_t *packet, size_t size, uint32_t now) {
  if (!packet || size == 0 || size % 10 != 0) {
    dropped_++;
    return false;
  }
  bool changed = false;
  for (size_t off = 0; off < size; off += 10) {
    const uint16_t id = (uint16_t)(packet[off] | (packet[off + 1] << 8));
    frames_++;
    note(id, packet + off + 2);
    changed = decode(id, packet + off + 2, now) || changed;
  }
  if (changed) last_update_ms_ = now;
  return changed;
}

void Ff02Decoder::set_brake(int source, bool on) {
  brakes_[source] = on;
  s_.braking = brakes_[0] || brakes_[1] || brakes_[2];
  s_.decoded |= Ff02State::F_BRAKE;
}

bool Ff02Decoder::decode(uint16_t id, const uint8_t *p, uint32_t) {
  auto rd = [p](unsigned start, unsigned len) { return bits(p, start, len); };
  Ff02State &s = s_;

  // Exact-ID messages (UNCONFIRMED mappings; see header).
  if (id == 0x1399) {
    const uint32_t left = rd(4, 2), right = rd(6, 2);
    if (left != 3) { s.blind_l = left == 1 || left == 2; s.decoded |= Ff02State::F_BLIND_L; }
    if (right != 3) { s.blind_r = right == 1 || right == 2; s.decoded |= Ff02State::F_BLIND_R; }
    s.limit_kph = (int)rd(8, 5) * 5;
    s.decoded |= Ff02State::F_LIMIT;
    // Confirmed on a HW4 car from nRF logs: 2 = available (manual driving), 6 = FSD engaged. Documented values 3/4/5 are
    // the other active modes; 7 is treated as active too. 8 and up are aborting / fault states.
    const uint32_t ap = rd(0, 4);
    s.autosteer = ap >= 3 && ap <= 7;
    s.hands = (uint8_t)rd(42, 4);  // unconfirmed: only values 1 and 2 seen in logs so far (no nag happened)
    s.decoded |= Ff02State::F_ASSIST;
    return true;
  }
  if (id == 0x12B9) {
    const uint32_t acc = rd(12, 4);  // 3 HOLD, 4 ON
    s.cruise_active = acc == 3 || acc == 4;
    const uint32_t set = rd(0, 12);  // 0.1 km/h, 4095 = none
    if (set != 4095) s.cruise_kph = roundf(set * 0.1f);
    s.decoded |= Ff02State::F_CRUISE;
    return true;
  }

  switch (id & 0x0FFF) {
    case 0x3F5: {  // turn signals: 1 = on (dark phase), 2 = on (lit phase)
      const uint32_t l = rd(0, 2), r = rd(2, 2);
      s.turn_l = l == 1 || l == 2;
      s.turn_r = r == 1 || r == 2;
      s.lit_l = l == 2;
      s.lit_r = r == 2;
      s.decoded |= Ff02State::F_TURN;
      return true;
    }
    case 0x257: {
      if (id != 0x0257) return false;
      const uint32_t raw = rd(12, 12);
      const float kph = raw * 0.08f - 40.0f;
      if (raw == 4095 || kph < -40 || kph > 300) return false;
      s.speed_kph = fabsf(kph);
      s.speed_metric = rd(33, 1) != 0;
      s.decoded |= Ff02State::F_SPEED | Ff02State::F_SPEED_UNIT;
      // Prefer the car's own UI speed when it agrees with vehicle speed (+-max(3, 5 %)).
      const uint32_t ui = rd(24, 9);
      const float ui_kph = ui * (s.speed_metric ? 1.0f : KPH_PER_MPH);
      const float tol = fmaxf(3.0f, 0.05f * s.speed_kph);
      s.have_ui_speed = ui < 511 && ui_kph <= 300 && fabsf(ui_kph - s.speed_kph) <= tol;
      s.ui_speed_raw = (uint16_t)ui;
      return true;
    }
    case 0x292: {
      if (id != 0x0292) return false;
      const float pct = rd(10, 10) * 0.1f;
      s.soc_292_tenths = (int)rd(10, 10);
      s.soc_292_min = (int)rd(0, 10);
      s.soc_292_max = (int)rd(20, 10);
      s.soc_292_ave = (int)rd(30, 10);
      if (pct > 100 || soc_seen_from_033a_) return false;
      s.battery_pct = (int)floorf(pct);
      s.decoded |= Ff02State::F_BATTERY;
      return true;
    }
    case 0x3DF:
      if (id != 0x03DF) return false;
      s.display_dark = rd(22, 1) != 0;  // the car's day/night screen mode: drives the backlight level
      s.decoded |= Ff02State::F_DISPLAY;
      return true;
    case 0x293:
      if (id != 0x0293) return false;
      s.dist_km = rd(13, 1) != 0;
      s.decoded |= Ff02State::F_DIST_UNIT;
      return true;
    case 0x33A: {
      if (id != 0x033A) return false;
      bool changed = false;
      const uint32_t pct = rd(20, 7);
      if (pct <= 100) {
        s.battery_pct = (int)pct;
        s.soc_033a = (int)pct;
        s.decoded |= Ff02State::F_BATTERY;
        soc_seen_from_033a_ = true;
        changed = true;
      }
      const uint32_t range_mi = rd(0, 10);
      const float km = range_mi * 1.6094107f;
      if (km <= 1200) {
        s.range_raw_mi = (int)range_mi;
        s.range_km = (int)roundf(km);
        s.decoded |= Ff02State::F_RANGE;
        changed = true;
      } else if (s.range_raw_mi >= 0) {
        s.range_raw_mi = s.range_km = -1;  // sentinel retires the previous value
        s.decoded &= ~Ff02State::F_RANGE;
        changed = true;
      }
      return changed;
    }
    case 0x118: {
      if (id != 0x0118) return false;
      bool changed = false;
      const uint32_t gear = rd(21, 3);
      if (gear >= 1 && gear <= 4) {
        s.gear = "PRND"[gear - 1];
        s.decoded |= Ff02State::F_GEAR;
        changed = true;
      }
      const uint32_t b = rd(19, 2);
      if (b != 2) {
        set_brake(0, b == 1);
        changed = true;
      }
      return changed;
    }
    case 0x132: {
      const float v = rd(0, 16) * 0.01f;
      int32_t cur = (int32_t)rd(16, 16);
      if (cur >= 0x8000) cur -= 0x10000;
      const float kw = v * (cur * -0.1f) / 1000.0f;
      if (v <= 100 || v >= 500 || kw <= -300 || kw >= 300) return false;
      s.power_kw = kw;
      s.power_norm = fminf(1.0f, fmaxf(-1.0f, kw / 100.0f));
      s.decoded |= Ff02State::F_POWER;
      return true;
    }
    case 0x145:
      set_brake(1, rd(31, 1) == 1 || rd(29, 2) == 2);
      return true;
    case 0x3C2:
      if (rd(0, 2) != 0) return false;
      set_brake(2, rd(60, 1) == 1);
      return true;
    default:
      return false;
  }
}

Telemetry to_telemetry(const Ff02State &s, bool fresh) {
  Telemetry t;
  t.fresh = fresh;
  t.gear = s.gear ? s.gear : 'P';
  t.battery_pct = s.battery_pct;      // -1 = unknown; the UI shows "--"
  const Options &o = options();
  auto from_kph = [&](float kph) { return (int)roundf(o.kmh ? kph : kph / KPH_PER_MPH); };
  auto from_car = [&](int v) {  // value in the car's own display unit -> the unit chosen at build time
    if (s.speed_metric == o.kmh) return v;
    return (int)roundf(o.kmh ? v * KPH_PER_MPH : v / KPH_PER_MPH);
  };
  t.range = o.km ? s.range_km : s.range_raw_mi;
  if (s.decoded_has(Ff02State::F_SPEED)) t.speed = s.have_ui_speed ? from_car((int)s.ui_speed_raw) : from_kph(s.speed_kph);
  t.power_kw = s.power_kw;
  // Charging = parked and pushing power in (same rule as the ScreenMate HUD: gear P and power below -2.5 % of 100 kW).
  t.charging = (s.gear == 'P' || s.gear == 0) && s.decoded_has(Ff02State::F_POWER) && s.power_kw < -2.5f;
  t.brake = s.braking;
  t.fsd = s.autosteer;
  t.nag = !s.autosteer ? 0 : s.hands == 3 ? 1 : ((s.hands >= 4 && s.hands <= 7) || s.hands == 9) ? 2 : 0;
  t.display = s.decoded_has(Ff02State::F_DISPLAY) ? (s.display_dark ? 2 : 1) : 0;
  t.bsi_l = s.blind_l;
  t.bsi_r = s.blind_r;
  t.sig_l = s.turn_l ? (s.lit_l ? Signal::OnLit : Signal::OnDark) : Signal::Off;
  t.sig_r = s.turn_r ? (s.lit_r ? Signal::OnLit : Signal::OnDark) : Signal::Off;
  // Cruise: treated as km/h like the ScreenMate HUD (unconfirmed). Limit is assumed to be in the car's display unit (unconfirmed).
  t.limit = s.limit_kph > 0 ? from_car(s.limit_kph) : 0;
  t.cruise = (s.cruise_active && s.cruise_kph > 0) ? from_kph(s.cruise_kph) : 0;
  return t;
}

}  // namespace core
