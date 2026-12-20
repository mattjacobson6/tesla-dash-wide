#pragma once
#include "core/telemetry.h"

namespace ui {

void hud_init();                              // build all views on the active LVGL screen
void hud_update(const core::Telemetry &t);    // cheap: only touches widgets whose value changed
void hud_set_caption(const char *text);
void hud_set_battery_mode(int mode);          // drive / park / reverse views: 0 = percent only, 1 = miles only, 2 = both
void hud_set_stale_text(const char *text);    // message under the dashes in the no-telemetry view       // tiny dim demo caption, bottom-left ("" hides it)

}  // namespace ui
