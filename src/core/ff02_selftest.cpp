#include "ff02_selftest.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ff02.h"

namespace core {
#if __has_include("../../gen/ff02_vectors.inc")
namespace {
struct Vec {
  const char *name, *hex;
  bool change;
  uint32_t has;
  double speed_kph;
  int batt, range_km, limit_kph;
  char gear;
  bool tl, tr, tll, trl, bl, br, brk, ap;
  double power;
  bool metric, dist_km;
};
const Vec VECS[] = {
#include "../../gen/ff02_vectors.inc"
};
int hexbyte(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10; }
}  // namespace

int ff02_selftest(char *rep, size_t n, int *total) {
  int fails = 0, off = 0;
  const int count = (int)(sizeof VECS / sizeof VECS[0]);
  if (total) *total = count;
  if (n) rep[0] = 0;
  static Ff02Decoder d;  // static: the decoder holds a large ID census and must never live on the task stack
  for (const Vec &v : VECS) {
    uint8_t buf[300];
    size_t len = strlen(v.hex) / 2;
    for (size_t i = 0; i < len && i < sizeof buf; i++) buf[i] = hexbyte(v.hex[2 * i]) * 16 + hexbyte(v.hex[2 * i + 1]);
    d.reset();
    const bool changed = d.consume(buf, len, 1000);
    const Ff02State &s = d.state();
    const char *why = nullptr;
    auto has = [&](int bit) { return (v.has >> bit) & 1; };
    if (changed != v.change) why = "change";
    else if (has(0) && fabs(s.speed_kph - v.speed_kph) > 0.011) why = "speed";
    else if (has(1) && s.battery_pct != v.batt) why = "batt";
    else if (has(2) && s.range_km != v.range_km) why = "range";
    else if (has(3) && s.limit_kph != v.limit_kph) why = "limit";
    else if (has(4) && s.gear != v.gear) why = "gear";
    else if (has(5) && s.turn_l != v.tl) why = "turnL";
    else if (has(6) && s.turn_r != v.tr) why = "turnR";
    else if (has(7) && s.lit_l != v.tll) why = "litL";
    else if (has(8) && s.lit_r != v.trl) why = "litR";
    else if (has(9) && s.blind_l != v.bl) why = "blindL";
    else if (has(10) && s.blind_r != v.br) why = "blindR";
    else if (has(11) && s.braking != v.brk) why = "brake";
    else if (has(12) && s.autosteer != v.ap) why = "assist";
    else if (has(13) && fabs(s.power_norm - v.power) > 0.0006) why = "power";
    else if (has(14) && s.speed_metric != v.metric) why = "spdunit";
    else if (has(15) && s.dist_km != v.dist_km) why = "distunit";
    if (why) {
      fails++;
      if (off < (int)n - 40) off += snprintf(rep + off, n - off, "%s:%s ", v.name, why);
    }
  }
  return fails;
}
#else
int ff02_selftest(char *rep, size_t n, int *total) {
  if (n) snprintf(rep, n, "no vectors");
  if (total) *total = 0;
  return -1;
}
#endif
}  // namespace core
