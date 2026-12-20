#pragma once
#include <stdint.h>
#include "core/telemetry.h"

namespace sources {

// Scripted demo drive. Tap steps to the next scenario; long-press toggles autoplay.
class DemoSource {
 public:
  void poll(uint32_t now_ms, core::Telemetry &out);
  void next(uint32_t now_ms);
  void toggle_auto(uint32_t now_ms);
  const char *caption() const;  // scenario name, with autoplay marker
  static int count();

 private:
  int idx_ = 0;
  uint32_t start_ms_ = 0;
  bool auto_ = true;
  bool started_ = false;
};

}  // namespace sources
