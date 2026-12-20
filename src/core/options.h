#pragma once

// Build-time options. Release builds lock these in with -D flags (see platformio.ini); the dev build starts from the
// same defaults but lets you change them on-device (dev "OPTIONS" page, saved in flash). Pure C++ so the UI, the
// decoder and the PC renderer share it.
//
//   HUD_KMH 1        speed in km/h instead of mph
//   HUD_KM 1         distances (range) in km instead of miles
//   HUD_EURO_SIGN 1  European round speed-limit sign instead of the US rectangle
//   HUD_FLIP 1       rotate the picture 180 degrees (mount the display upside down)
#ifndef HUD_KMH
#define HUD_KMH 0
#endif
#ifndef HUD_KM
#define HUD_KM 0
#endif
#ifndef HUD_EURO_SIGN
#define HUD_EURO_SIGN 0
#endif
#ifndef HUD_FLIP
#define HUD_FLIP 0
#endif

namespace core {

struct Options {
  bool kmh = HUD_KMH;
  bool km = HUD_KM;
  bool euro_sign = HUD_EURO_SIGN;
  bool flip = HUD_FLIP;
};

Options &options();  // live values; only the dev build ever changes them

}  // namespace core
