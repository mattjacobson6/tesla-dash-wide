# tesla-dash-wide

> **Inspired by [ScreenMate HUD (babahanoglu/tesla-mini-hud)](https://github.com/babahanoglu/tesla-mini-hud).** That project defined the ScreenMate BLE data stream and gave me the idea for a small, ESP32-based Tesla dashboard. If you want a different form factor (it targets a round 466×466 AMOLED) or much more configurability (themes, dashboard styles, units, rotation, firmware updates), use that project.

**tesla-dash-wide** is the deliberately small sibling: a **lightweight, stripped-down** HUD for a **wide, short bar** (LilyGO T-Display-S3-Long, 640×180) that sits low on the dash **without covering the air vents**. It reads the car's live data over Bluetooth LE from a ScreenMate BLE transmitter in the OBD2 port and draws one clean, high-contrast layout you can read at a glance.

![tesla-dash-wide on the dash](docs/images/hero.webp)

> **Status:** a personal project, used daily on one HW4 Model 3 Performance with FSD. Not affiliated with Tesla, LilyGO or ScreenMate. Use at your own risk, and don't let a display distract you while driving.

## Features

- **Two release builds:** **US** (mph, miles, US speed-limit sign) and **Euro** (km/h, km, European round speed-limit sign). Units, sign style and orientation are locked in at compile time, so each build is simple.
- **Drive view:** huge speed number, battery readout, power bar (draw and regen), speed-limit sign, cruise "SET" chip
- **Reverse, Park and Charging views:** white-framed reverse with hazard-stripe header and R tile, a calm parked battery readout, a green-outlined charging view with big percent and kW
- **Edge cues that never cover the numbers:** turn-signal glows that blink with the real indicator, a steady red blind-spot warning (only while you signal toward it), a blue outline when FSD is engaged, and a flashing blue border for the hands-on-wheel nag
- **Battery bar changes color:** amber at 20 % and red at 10 %
- **Auto dimming:** follows the car's own day/night screen mode, with separate day and night brightness and a smooth fade
- **Touch settings (long-press):** day brightness, night brightness, battery shown as percent / miles / both, forget transmitter
- **Settings survive power cycles**, and the HUD powers up and down with the car and reconnects on its own
- **Read-only and safe:** the firmware only enables notifications on the transmitter's data characteristic. It never writes to the transmitter or its firmware-update service
- **Small and fast:** about 970 KB of flash and 40 KB of RAM in the release build, with partial redraws that take a few milliseconds

### Simplicity is the point

Only things you change often are settings on the device: **brightness** and **how the battery is shown**. Things you set once and forget (units, speed-limit sign style, orientation) are build options, so the release builds have one layout and a one-page menu. If you want a menu for everything, the ScreenMate HUD above is built for that. For other combinations, and the dev build, see the [advanced guide](docs/advanced.md).

## Screens

| Drive (US build) | Drive (Euro build) |
|---|---|
| ![Drive, US build](docs/images/screens/01_drive.png) | ![Drive, Euro build](docs/images/screens-eu/01_drive.png) |
| **Drive + cruise set (US build)** | **Drive + cruise set (Euro build)** |
| ![Drive with cruise, US build](docs/images/screens/02_drive_cruise.png) | ![Drive with cruise, Euro build](docs/images/screens-eu/02_drive_cruise.png) |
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

## Getting started

**You need**

| Part | Notes |
|------|-------|
| [LilyGO T-Display-S3-Long](https://link.amazon/B0cwkM2sB) (affiliate link) | ESP32-S3R8, 16 MB flash, 8 MB PSRAM, AXS15231B QSPI panel, **CST3530 touch revision** |
| ScreenMate BLE transmitter | OBD2 plug, powers up and down with the car |
| 5 V supply | Mine runs from an OBD2-to-USB adapter, so the HUD turns off with the car |

**1. Flash the display.** Open the **[web flasher](https://mattjacobson6.github.io/tesla-dash-wide/flash/)** in desktop Chrome or Edge, plug the display into your computer with a USB data cable, pick **US** or **Euro**, click **Install** and choose the port. If the board isn't listed, hold its **BOOT** button while plugging it in.

**2. Pair.** Plug the ScreenMate transmitter into the car's OBD2 port. On first boot the HUD lists nearby transmitters: tap yours.

**3. Use it.** The HUD powers up with the car. **Long-press** the screen for settings (brightness, battery readout, forget transmitter).

Prefer a different flasher? Download `tesla-dash-wide-us.bin` or `tesla-dash-wide-eu.bin` from the [latest release](https://github.com/mattjacobson6/tesla-dash-wide/releases/latest) and flash that one file at offset `0x0`: either at [web.esphome.io](https://web.esphome.io) (Connect, Install, choose the file) or with `esptool.py --chip esp32s3 write_flash 0x0 tesla-dash-wide-us.bin`.

Want to build it yourself, or change units, sign style or orientation? See the [advanced guide](docs/advanced.md).

## 3D-printed holder

*Coming soon.* A printable dash holder that fits the **PC Shell** version of the LilyGO T-Display-S3-Long, sitting low so it doesn't cover the air vents. Photos and print files will be added here.

## How it works

```
Tesla CAN bus ──► ScreenMate BLE transmitter (OBD2) ──BLE notify (FF02)──► T-Display-S3-Long ──► 640×180 HUD
```

- The transmitter streams batches of 10-byte frames: a little-endian ID plus an 8-byte CAN payload. [`src/core/ff02.cpp`](src/core/ff02.cpp) decodes the few signals the HUD needs: speed, gear, battery, power, turn signals, blind spots, autopilot state, speed limit and day/night. The mapping table, with what is confirmed and what is not, is in [docs/protocol.md](docs/protocol.md).
- Link handling lives in [`src/sources/ble_ff02.cpp`](src/sources/ble_ff02.cpp) (NimBLE). The transmitter only answers service discovery after the link is secured, a 10 s silence watchdog drops dead links, and the UI marks data stale after 1.5 s.
- Rendering is LVGL 8.3 in partial-render mode. The panel is natively portrait, so each dirty rectangle is rotated 90° and pushed over QSPI. Edge glows redraw only small rectangles.
- Touch uses a small driver for the CST3530 controller, written from scratch ([`src/hal/touch.cpp`](src/hal/touch.cpp)).

## Known limitations

- The hands-on-wheel nag bits and the cruise "SET" state are inferred, not confirmed on every car and firmware.
- The car's day/night flag drives dimming. It is a binary flag, not an ambient-light reading.
- Battery percent can read one point off the car's own display (due to rounding).
- Tested on one car (HW4, FSD). Other models and hardware revisions may differ.

## Advanced

[docs/advanced.md](docs/advanced.md) covers building from source, the compile-time options, the dev build (diagnostics, demo drive, runtime options, signal capture) and the PC-side screenshot renderer. [docs/protocol.md](docs/protocol.md) lists the decoded CAN signals.

## Credits and licence

- [ScreenMate HUD](https://github.com/babahanoglu/tesla-mini-hud) is the inspiration, and its protocol notes were the starting point for the FF02 field mappings. This firmware, UI and layout are written from scratch and contain none of its code. Please see that project for its own licence terms.
- [LVGL](https://lvgl.io) (MIT), [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) (Apache-2.0), [Arduino_GFX](https://github.com/moononournation/Arduino_GFX) (display driver), Roboto Mono and Montserrat (SIL OFL, see `assets/fonts`).
- **Built with Claude.** This capability was developed with Claude (Anthropic's AI assistant) through Claude Code, with me guiding the design and manually testing every build on the hardware and in the car.
- This project is released under the [MIT licence](LICENSE).
