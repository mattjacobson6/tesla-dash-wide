# tesla-dash-wide

> **Inspired by [ScreenMate HUD (babahanoglu/tesla-mini-hud)](https://github.com/babahanoglu/tesla-mini-hud).** That project defined the ScreenMate BLE data stream and gave me the idea for a small, ESP32-based Tesla dashboard. If you want a different form factor (it targets a round 466×466 AMOLED) or much more configurability (themes, dashboard styles, units, rotation, firmware updates), use that project.

**tesla-dash-wide** is the deliberately small sibling: a **lightweight, stripped-down** HUD for a **wide, short bar** (LilyGO T-Display-S3-Long, 640×180) that sits low on the dash **without covering the air vents**. It reads the car's live data over Bluetooth LE from a ScreenMate BLE transmitter in the OBD2 port and draws one clean, high-contrast layout you can read at a glance.

![tesla-dash-wide on the dash](docs/images/hero.webp)

> **Status:** a personal project, used daily on one HW4 Model 3 Performance with FSD. Not affiliated with Tesla, LilyGO or ScreenMate. Use at your own risk, and don't let a display distract you while driving.

## Features

- **Drive view:** huge speed number, battery readout, power bar (draw and regen), US-style speed-limit sign, cruise "SET" chip
- **Reverse, Park and Charging views:** white-framed reverse with hazard-stripe header and R tile, a calm parked battery readout, a green-outlined charging view with big percent and kW
- **Edge cues that never cover the numbers:** turn-signal glows that blink with the real indicator, a steady red blind-spot warning (only while you signal toward it), a blue outline when FSD is engaged, and a flashing blue border for the hands-on-wheel nag
- **Battery bar changes color:** amber at 20 % and red at 10 %
- **Auto dimming:** follows the car's own day/night screen mode, with separate day and night brightness and a smooth fade
- **Touch settings (long-press):** day brightness, night brightness, battery shown as percent / miles / both, forget transmitter
- **Two release builds, US and Euro:** units (mph or km/h, miles or km), US or European speed-limit sign, and orientation are locked in at compile time
- **Settings survive power cycles**, and the HUD powers up and down with the car and reconnects on its own
- **Stale-data view:** dashes and a message when the data link goes quiet (1.5 s), then it reconnects
- **Read-only and safe:** the firmware only enables notifications on the transmitter's data characteristic. It never writes to the transmitter or its firmware-update service
- **Small and fast:** about 970 KB of flash and 40 KB of RAM in the release build, with partial redraws that take a few milliseconds
- **Dev build extras:** diagnostics pages, a demo drive with a scenario for every view, a decoder self-test and a Wi-Fi capture recorder for finding new signals
- **No hardware needed to see the UI:** a PC-side renderer produces the screenshots below

### Simplicity is the point

Only things you change often are settings on the device: **brightness** and **how the battery is shown**. Things you set once and forget are **build options** locked in at compile time, so the release builds have one layout and a one-page menu:

| Option | US build | Euro build |
|---|---|---|
| Speed | mph | km/h |
| Range | miles | km |
| Speed-limit sign | US rectangle | European round sign |
| Orientation | normal | normal |

Two builds are published, **US** and **Euro**. The **dev build** exposes every option on the device (Settings > OPTIONS), and an upside-down mount (180° flip) is one flag away. If you want a menu for everything, the ScreenMate HUD above is built for that.

## Screens

These are rendered by the real firmware UI code on a PC (see [Screenshots](#screenshots)), not mock-ups.

| Drive | Drive + cruise set |
|---|---|
| ![Drive](docs/images/screens/01_drive.png) | ![Drive with cruise](docs/images/screens/02_drive_cruise.png) |
| **FSD engaged** | **Hands-on-wheel nag** |
| ![FSD](docs/images/screens/03_fsd.png) | ![Nag](docs/images/screens/04_fsd_hands_on_warning.png) |
| **Signal into a blind spot** | **Hazards** |
| ![Blind spot](docs/images/screens/07_fsd_signal_into_blind_spot.png) | ![Hazards](docs/images/screens/12_hazards.png) |
| **Reverse** | **Park** |
| ![Reverse](docs/images/screens/13_reverse.png) | ![Park](docs/images/screens/15_park.png) |
| **Low battery** | **Charging** |
| ![Low battery](docs/images/screens/16_low_battery_18.png) | ![Charging](docs/images/screens/18_charging.png) |
| **No data** | **Settings** |
| ![No data](docs/images/screens/19_no_telemetry.png) | ![Settings](docs/images/screens/settings.png) |

All 19 scenarios: [US contact sheet](docs/images/screens/sheet.png). The Euro build:

| Drive | FSD + cruise set |
|---|---|
| ![Euro drive](docs/images/screens-eu/01_drive.png) | ![Euro FSD](docs/images/screens-eu/03_fsd.png) |

[Euro contact sheet](docs/images/screens-eu/sheet.png).

## How it works

```
Tesla CAN bus ──► ScreenMate BLE transmitter (OBD2) ──BLE notify (FF02)──► T-Display-S3-Long ──► 640×180 HUD
```

- The transmitter streams batches of 10-byte frames: a little-endian ID plus an 8-byte CAN payload. [`src/core/ff02.cpp`](src/core/ff02.cpp) decodes the few signals the HUD needs: speed, gear, battery, power, turn signals, blind spots, autopilot state, speed limit and day/night. The mapping table, with what is confirmed and what is not, is in [docs/protocol.md](docs/protocol.md).
- Link handling lives in [`src/sources/ble_ff02.cpp`](src/sources/ble_ff02.cpp) (NimBLE). The transmitter only answers service discovery after the link is secured, a 10 s silence watchdog drops dead links, and the UI marks data stale after 1.5 s.
- Rendering is LVGL 8.3 in partial-render mode. The panel is natively portrait, so each dirty rectangle is rotated 90° and pushed over QSPI. Edge glows redraw only small rectangles.
- Touch uses a small driver for the CST3530 controller, written from scratch ([`src/hal/touch.cpp`](src/hal/touch.cpp)).

## Hardware

| Part | Notes |
|------|-------|
| LilyGO T-Display-S3-Long | ESP32-S3R8, 16 MB flash, 8 MB PSRAM, AXS15231B QSPI panel, **CST3530 touch revision** |
| ScreenMate BLE transmitter | OBD2 plug, powers up and down with the car |
| 5 V supply | Mine runs from an OBD2-to-USB adapter, so the HUD turns off with the car |

## Download and flash

Every release has one merged `.bin` per build (flash it at offset `0x0`):

| File | What it is |
|---|---|
| `tesla-dash-wide-us.bin` | mph, miles, US speed-limit sign |
| `tesla-dash-wide-eu.bin` | km/h, km, European speed-limit sign |
| `tesla-dash-wide-dev.bin` | diagnostics, demo drive, runtime options |

- **In the browser:** the web flasher (GitHub Pages for this repo) works in desktop Chrome or Edge. Or open [web.esphome.io](https://web.esphome.io), connect the board, choose Install and pick the `.bin`.
- **esptool:** `esptool.py --chip esp32s3 write_flash 0x0 tesla-dash-wide-us.bin`

## Build from source

Requires [PlatformIO](https://platformio.org/).

```bash
pio run -e hud-us -t upload     # release, US units
pio run -e hud-eu -t upload     # release, km/h + European sign
pio run -e dev -t upload        # dev build with every option switchable
```

Each build also writes its merged image to `release/tesla-dash-wide-<variant>.bin`. For a combination that isn't published, copy an environment in `platformio.ini` and set the flags from [`src/core/options.h`](src/core/options.h): `HUD_KMH`, `HUD_KM`, `HUD_EURO_SIGN`, `HUD_FLIP`.

On first boot the HUD scans for ScreenMate transmitters; tap yours to pair. The dev build adds a **DEMO** button so you can see every screen without a car.

## Screenshots

[`tools/render/`](tools/render/) builds the real UI (`hud.cpp`, `screens.cpp`, the fonts, the LVGL config) for the PC and writes one PNG per demo scenario. It needs only a C/C++ compiler (the script uses [Zig](https://ziglang.org/download/) as a drop-in one) and the LVGL sources PlatformIO fetches on the first `pio run` (set `LVGL=` if yours is elsewhere):

```bash
ZIG=/path/to/zig sh tools/render/build.sh                # US build: tools/render/out/us/*.png
VARIANT=eu ZIG=/path/to/zig sh tools/render/build.sh     # Euro build: tools/render/out/eu/*.png
```

## Known limitations

- The hands-on-wheel nag bits and the cruise "SET" state are inferred, not confirmed on every car and firmware.
- The car's day/night flag drives dimming. It is a binary flag, not an ambient-light reading.
- Battery percent can read one point off the car's own display.
- The charge limit is not decoded.
- A temperature readout (and a °C/°F option) is not implemented; no temperature signal is decoded yet.
- Tested on one car (HW4, FSD). Other models and hardware revisions may differ.

## Credits and licence

- [ScreenMate HUD](https://github.com/babahanoglu/tesla-mini-hud) is the inspiration, and its protocol notes were the starting point for the FF02 field mappings. This firmware, UI and layout are written from scratch and contain none of its code. Please see that project for its own licence terms.
- [LVGL](https://lvgl.io) (MIT), [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) (Apache-2.0), [Arduino_GFX](https://github.com/moononournation/Arduino_GFX) (display driver), Roboto Mono and Montserrat (SIL OFL, see `assets/fonts`).
- This project is released under the [MIT licence](LICENSE).
