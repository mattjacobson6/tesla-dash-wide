#include "settings.h"
#include <Preferences.h>
#include "core/options.h"

namespace hal {
namespace {
Settings cur;
constexpr const char *NS = "hud";
}  // namespace

Settings &settings() { return cur; }

void settings_load() {
  Preferences p;
  if (!p.begin(NS, true)) return;  // namespace not created yet: keep the defaults
  uint8_t n = p.getUChar("night", cur.night_pct);
  cur.night_pct = n < 10 ? 10 : n > 100 ? 100 : n;
  n = p.getUChar("day", cur.day_pct);
  cur.day_pct = n < 10 ? 10 : n > 100 ? 100 : n;
  const uint8_t m = p.getUChar("batt", cur.batt_mode);
  cur.batt_mode = m > 2 ? 2 : m;
#ifdef HUD_DEV  // release builds ignore stored options: what was compiled in is what you get
  core::Options &o = core::options();
  o.kmh = p.getBool("kmh", o.kmh);
  o.km = p.getBool("km", o.km);
  o.euro_sign = p.getBool("euro", o.euro_sign);
  o.flip = p.getBool("flip", o.flip);
#endif
  p.end();
}

void settings_save() {
  Preferences p;
  if (!p.begin(NS, false)) return;
  p.putUChar("day", cur.day_pct);
  p.putUChar("night", cur.night_pct);
  p.putUChar("batt", cur.batt_mode);
#ifdef HUD_DEV
  const core::Options &o = core::options();
  p.putBool("kmh", o.kmh);
  p.putBool("km", o.km);
  p.putBool("euro", o.euro_sign);
  p.putBool("flip", o.flip);
#endif
  p.end();
}

}  // namespace hal
