#pragma once
#include "sources/ble_ff02.h"

namespace ui {

struct ScreenCallbacks {
  void (*pick)(int index);   // a peer row was tapped (index into the array last given to picker_set_peers)
  void (*demo)();            // "Demo drive" tapped
  void (*rescan)();          // "Rescan" tapped
  void (*forget)();          // "Forget transmitter" tapped in diagnostics
  void (*close_diag)();      // "Close" tapped in diagnostics
  void (*next_diag)();       // "Next" tapped in diagnostics (switch page)
  void (*cap_open)();        // "Capture" tapped in diagnostics
  void (*cap_back)();        // "Back" tapped on the capture page
  void (*cap_mark)(int label);  // a state button on the capture page (index into capture labels)
  void (*cap_wifi)();        // "Wi-Fi" toggle on the capture page
  void (*cap_clear)();       // "Clear" on the capture page
  void (*bright_step)(int which, int delta);  // brightness "-" (-1) / "+" (+1) in settings; which: 0 = day, 1 = night
  void (*batt_toggle)();     // "Battery shown as" tapped in settings
  void (*pick_long)();       // long-press on the transmitter list: open settings (so they are reachable before pairing)
  void (*opt_toggle)(int which);  // dev build options page: 0 speed unit, 1 distance unit, 2 sign style, 3 flip
};

void screens_init(const ScreenCallbacks &cb);

void picker_show(bool on);
bool picker_visible();
void picker_set_peers(const sources::BlePeer *peers, int n, const char *status);

void diag_show(bool on);
bool diag_visible();
void diag_set_text(const char *text);

bool settings_visible();    // release: the settings page (long-press); dev: the page under diagnostics > SETTINGS
void settings_set_values(int day_pct, int night_pct, int batt_mode);  // refresh the settings controls

void options_set_values(bool kmh, bool km, bool euro_sign, bool flip);  // dev build options page labels (no-op in release)

void cap_show(bool on);
bool cap_visible();
void cap_set_text(const char *text);

}  // namespace ui
