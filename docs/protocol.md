# FF02 telemetry: what this firmware decodes

The ScreenMate BLE transmitter sends CAN data as BLE notifications on characteristic **FF02**. One notification is N × 10 bytes. Each 10-byte frame is a little-endian `u16` id followed by an 8-byte payload (bits numbered LSB-first). The top nibble of the id is a bus flag; the CAN id is `id & 0x0FFF`. Messages that must come from the main bus are matched on the full id.

Decoder: [`src/core/ff02.cpp`](../src/core/ff02.cpp). Everything below is what the code does today. **"Confirmed"** means checked against logs from a HW4 Model 3 Performance with FSD; the rest comes from the ScreenMate HUD's protocol notes and has not been verified independently.

| CAN id | Bits (start, len) | Meaning | Status |
|---|---|---|---|
| `0x0257` | 12, 12 | Vehicle speed: `raw × 0.08 − 40` km/h (4095 = invalid) | works on the test car |
| `0x0257` | 24, 9 / 33, 1 | The car's own UI speed, and its unit flag (1 = km/h). Preferred when it agrees with vehicle speed within max(3, 5 %) | works on the test car |
| `0x0292` | 10, 10 | State of charge, 0.1 % steps. Ignored once `0x033A` is seen | HUD read 71 when the car showed 70 |
| `0x033A` | 20, 7 / 0, 10 | State of charge in whole percent / rated range in miles | works |
| `0x0118` | 21, 3 | Gear: 1 P, 2 R, 3 N, 4 D | works |
| `0x0118` | 19, 2 | Brake pedal (1 = pressed, 2 = unknown) | |
| `0x0132` | 0, 16 / 16, 16 | Pack voltage `× 0.01` V, current `× −0.1` A (signed); power = V × I. Positive = draw | works |
| `0x03F5` | 0, 2 / 2, 2 | Turn signals left / right: 1 = on (dark phase), 2 = on (lit phase) | works |
| `0x0293` | 13, 1 | Distance unit (1 = km) | |
| `0x1399` | 0, 4 | Autopilot state: 2 = available / manual, 6 = FSD engaged. 3–7 are treated as active | **confirmed** (2, 6) |
| `0x1399` | 4, 2 / 6, 2 | Blind-spot left / right (1 or 2 = occupied, 3 = unknown) | |
| `0x1399` | 8, 5 | Speed limit × 5, in the car's display unit | |
| `0x1399` | 42, 4 | Hands-on-wheel level: 3 = visual nag, 4–7 and 9 = urgent | **unconfirmed** |
| `0x12B9` | 12, 4 / 0, 12 | Cruise state (3 hold, 4 on) / set speed in 0.1 km/h | state nibble never changed in captures; **unconfirmed** |
| `0x03DF` | 22, 1 | The car's screen is in night mode (drives the dimmer) | **unconfirmed** |
| `0x0145`, `0x03C2` | 31, 1 / 29, 2 and 60, 1 | Additional brake sources, OR-ed into the brake flag | |

**Charging** is derived, not read: parked (gear P) and power below −2.5 kW.

**Not decoded:** the charge limit. The dev build's Wi-Fi capture recorder (`src/sources/capture.cpp`) and `tools/analyze_capture.py` can find which bits change when you toggle a state in the car, which is how the autopilot and display-mode bits were located.

## Link behaviour

- The transmitter only answers service discovery after the connection is secured, so the firmware calls `secureConnection()` first.
- Whole connect → discover → subscribe path has a 12 s deadline.
- The firmware only writes the notification-enable descriptor (CCCD). It never writes the transmitter's other characteristics or services, including its firmware-update service.
- 10 s without any notification drops the link and retries. The UI shows the stale view after 1.5 s without a data update.
