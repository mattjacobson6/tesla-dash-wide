# Advanced guide

## Build from source

Requires [PlatformIO](https://platformio.org/).

```bash
pio run -e hud-us -t upload     # release, US units
pio run -e hud-eu -t upload     # release, km/h + European sign
pio run -e dev -t upload        # dev build with every option switchable
```

Each build also writes one merged image, ready to flash at offset `0x0`, to `release/tesla-dash-wide-<variant>.bin`.

## Compile-time options

Release builds lock these in with `-D` flags (see `platformio.ini` and [`src/core/options.h`](../src/core/options.h)):

| Flag | Default (US build) | Euro build | Effect |
|---|---|---|---|
| `HUD_KMH` | 0 | 1 | speed in km/h instead of mph |
| `HUD_KM` | 0 | 1 | range in km instead of miles |
| `HUD_EURO_SIGN` | 0 | 1 | European round speed-limit sign instead of the US rectangle |
| `HUD_FLIP` | 0 | 0 | rotate the picture 180° (mount the display upside down) |

For a combination that isn't published (say, a km/h car with the US sign, or an upside-down mount), copy an environment in `platformio.ini`, extend its `build_flags` and build it:

```ini
[env:hud-custom]
extends = env:release-base
custom_variant = custom
build_flags =
    ${env.build_flags}
    -DHUD_KMH=1
    -DHUD_FLIP=1
```

Only brightness and the battery readout are settings on the device. A temperature readout (and a °C/°F option) is not implemented; no temperature signal is decoded yet.

## Dev build

`pio run -e dev -t upload` (or `tesla-dash-wide-dev.bin` from a release) adds, on top of the release firmware:

- **Diagnostics pages** with live decoder state, link status and per-message census.
- **Demo drive:** a scripted scenario for every view (drive, cruise, FSD, nag, signals, blind spots, reverse, park, low battery, charging, no data) so you can see every screen without a car. Use the DEMO button.
- **Options page** (Settings > OPTIONS): switch speed unit, distance unit, speed-limit sign style and 180° flip at run time. They are saved in flash.
- **Decoder self-test:** runs the decoder against test vectors. Generate them with `python tools/gen_ff02_vectors.py path/to/screenmate-ff02-v1.json` (a vector file from the ScreenMate HUD repository); without the file the test is skipped.
- **Wi-Fi capture recorder:** records which CAN bits change while you mark driving states (parked, manual, FSD on, ...) and serves the data to a phone over a temporary Wi-Fi hotspot. [`tools/analyze_capture.py`](../tools/analyze_capture.py) turns an export into a list of candidate signal bits. This is how new signals (autopilot state, display mode) were located.

## Rendering screenshots on a PC

[`tools/render/`](../tools/render/) builds the real UI (`hud.cpp`, `screens.cpp`, the fonts, the LVGL config) for the PC and writes one PNG per demo scenario, so you can see a layout change without flashing. It needs only a C/C++ compiler (the script uses [Zig](https://ziglang.org/download/) as a drop-in one) and the LVGL sources PlatformIO fetches on the first `pio run` (set `LVGL=` if yours is elsewhere):

```bash
ZIG=/path/to/zig sh tools/render/build.sh                # US build: tools/render/out/us/*.png
VARIANT=eu ZIG=/path/to/zig sh tools/render/build.sh     # Euro build: tools/render/out/eu/*.png
```

Each run also writes a `sheet.png` contact sheet of all scenarios.

## Releases and the web flasher

Pushing a `v*` tag runs [`.github/workflows/release.yml`](../.github/workflows/release.yml): it builds the three images, attaches them to a GitHub release and publishes the site from [`web/`](../web/) to GitHub Pages: the README rendered as the landing page at `/` (with the docs) and the web flasher at `/flash/`. Enable Pages once under Settings > Pages > Source: GitHub Actions, and allow `v*` tags under Settings > Environments > github-pages. To redeploy the site without a release, run the workflow by hand from `main`.
