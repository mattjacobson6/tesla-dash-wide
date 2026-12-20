#include "demo.h"
#include "core/options.h"
#include <math.h>
#include <stdio.h>

namespace sources {
using namespace core;
namespace {

constexpr uint32_t AUTO_STEP_MS = 6000;

float wob(float t, float period, float amp) { return amp * sinf(t * 6.2832f / period); }

void drive(float t, Telemetry &o, int base = 42) {
  o.gear = 'D';
  o.speed = base + (int)wob(t, 9, 6);
  o.power_kw = wob(t, 5, 45) - 5;  // some regen, some draw
  o.limit = 45;
}

Signal flasher(uint32_t ms) { return (ms / 400) % 2 ? Signal::OnDark : Signal::OnLit; }

struct Scenario {
  const char *name;
  void (*fill)(float t, uint32_t ms, Telemetry &o);
};

const Scenario SCENARIOS[] = {
    {"Drive", [](float t, uint32_t, Telemetry &o) { drive(t, o); o.limit = 35; o.speed = 28 + (int)wob(t, 8, 6); }},
    {"Drive + cruise", [](float t, uint32_t, Telemetry &o) { drive(t, o, 63); o.cruise = 65; o.limit = 65; o.power_kw = wob(t, 7, 12); }},
    {"FSD", [](float t, uint32_t, Telemetry &o) { drive(t, o, 63); o.fsd = true; o.cruise = 65; o.limit = 65; o.power_kw = wob(t, 7, 12); }},
    {"FSD + hands-on warning", [](float t, uint32_t, Telemetry &o) { drive(t, o, 63); o.fsd = true; o.nag = 1; o.cruise = 65; o.limit = 65; o.power_kw = wob(t, 7, 12); }},
    {"FSD + urgent hands-on", [](float t, uint32_t, Telemetry &o) { drive(t, o, 63); o.fsd = true; o.nag = 2; o.cruise = 65; o.limit = 65; o.power_kw = wob(t, 7, 12); }},
    {"FSD + left signal", [](float t, uint32_t ms, Telemetry &o) { drive(t, o, 63); o.fsd = true; o.cruise = 65; o.limit = 65; o.sig_l = flasher(ms); o.power_kw = 10; }},
    {"FSD + signal into blind spot", [](float t, uint32_t ms, Telemetry &o) { drive(t, o, 63); o.fsd = true; o.cruise = 65; o.limit = 65; o.sig_l = flasher(ms); o.bsi_l = true; o.power_kw = 8; }},
    {"FSD + right blind spot", [](float t, uint32_t, Telemetry &o) { drive(t, o, 63); o.fsd = true; o.cruise = 65; o.limit = 65; o.bsi_r = true; o.power_kw = 8; }},
    {"Left signal", [](float t, uint32_t ms, Telemetry &o) { drive(t, o, 28); o.limit = 25; o.sig_l = flasher(ms); o.power_kw = 6; }},
    {"Right blind spot", [](float t, uint32_t, Telemetry &o) { drive(t, o, 46); o.limit = 45; o.bsi_r = true; }},
    {"Signal into blind spot + brake", [](float t, uint32_t ms, Telemetry &o) { drive(t, o, 37); o.limit = 35; o.sig_l = flasher(ms); o.bsi_l = true; o.brake = true; o.power_kw = -38; }},
    {"Hazards", [](float t, uint32_t ms, Telemetry &o) { drive(t, o, 8); o.limit = 0; o.sig_l = o.sig_r = flasher(ms); o.power_kw = 0; }},
    {"Reverse", [](float t, uint32_t, Telemetry &o) { o.gear = 'R'; o.speed = 2 + (int)wob(t, 6, 1.2f); o.power_kw = 3; }},
    {"Reverse + blind spot", [](float t, uint32_t, Telemetry &o) { o.gear = 'R'; o.speed = 3; o.bsi_r = true; o.power_kw = 3; (void)t; }},
    {"Park", [](float, uint32_t, Telemetry &o) { o.gear = 'P'; }},
    {"Low battery (18%)", [](float t, uint32_t, Telemetry &o) { drive(t, o, 40); o.limit = 45; o.battery_pct = 18; o.range = 46; }},
    {"Critical battery (7%)", [](float, uint32_t, Telemetry &o) { o.gear = 'P'; o.battery_pct = 7; o.range = 17; }},
    {"Charging", [](float t, uint32_t ms, Telemetry &o) { o.gear = 'P'; o.charging = true; o.power_kw = -(11.2f + wob(t, 10, 0.3f)); o.battery_pct = 72 + (int)(ms / 4000 % 20); }},
    {"No telemetry", [](float, uint32_t, Telemetry &o) { o.fresh = false; }},
};
constexpr int N = sizeof(SCENARIOS) / sizeof(SCENARIOS[0]);

}  // namespace

int DemoSource::count() { return N; }

void DemoSource::next(uint32_t now) {
  idx_ = (idx_ + 1) % N;
  start_ms_ = now;
}

void DemoSource::toggle_auto(uint32_t now) {
  auto_ = !auto_;
  start_ms_ = now;
}

void DemoSource::poll(uint32_t now, Telemetry &o) {
  if (!started_) {
    started_ = true;
    start_ms_ = now;
  }
  if (auto_ && now - start_ms_ >= AUTO_STEP_MS) next(now);
  o = Telemetry{};
  o.fresh = true;
  o.battery_pct = 72;
  o.range = 182;
  SCENARIOS[idx_].fill((now - start_ms_) / 1000.0f, now, o);
  if (o.charging) o.range = o.battery_pct * 253 / 100;
  // The scenarios are written in US units; convert to the build's display units.
  if (options().kmh) {
    auto kmh = [](int mph) { return (int)lroundf(mph * 1.609344f); };
    o.speed = kmh(o.speed);
    o.limit = o.limit ? (kmh(o.limit) + 2) / 5 * 5 : 0;  // posted limits move in steps of 5
    o.cruise = o.cruise ? (kmh(o.cruise) + 2) / 5 * 5 : 0;
  }
  if (options().km) o.range = (int)lroundf(o.range * 1.609344f);
}

const char *DemoSource::caption() const {
  static char buf[64];
  snprintf(buf, sizeof buf, "%d/%d %s%s", idx_ + 1, N, SCENARIOS[idx_].name, auto_ ? "  [auto]" : "");
  return buf;
}

}  // namespace sources
