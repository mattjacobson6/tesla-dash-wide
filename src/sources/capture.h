#pragma once
// Capture mode: records the transmitter's raw CAN-over-BLE frames so unknown message mappings can be worked out offline.
//   * Segments: each mark() starts a new segment; per message ID and segment we keep the frame count and which bits were
//     ever 1 / ever 0. Counters and checksums toggle constantly, real state bits stay constant within a state, so
//     comparing segments isolates them (tools/analyze_capture.py).
//   * Raw log: every frame whose payload differs from the previous frame of the same ID, with a timestamp (PSRAM).
//   * Export: wifi_toggle() starts a temporary WPA2 access point (random password, shown on screen) serving
//     /segments.csv and /raw.csv read-only. It switches itself off after 10 minutes.
#include <stddef.h>
#include <stdint.h>

namespace capture {

constexpr int N_LABELS = 6;
const char *label_name(int i);  // PARKED MANUAL "FSD ON" "LANE CHG" TAKEOVER OTHER

void begin();                                                // allocate PSRAM buffers (safe to skip: capture stays off)
void feed(const uint8_t *packet, size_t len, uint32_t now_ms);  // one BLE notification (N x 10-byte frames)
void mark(int label, uint32_t now_ms);                       // start a new segment labelled with N_LABELS index
void clear();                                                // drop everything recorded so far

struct Stats {
  bool ok = false;           // buffers allocated
  uint32_t records = 0, capacity = 0;  // raw log fill
  uint32_t segments = 0;     // including the initial START segment
  uint32_t frames = 0;       // frames fed since clear()
  uint32_t ids = 0;          // distinct IDs seen
  int last_label = -1;
  uint32_t last_mark_ms = 0;
};
Stats stats();

bool wifi_active();
void wifi_toggle();
const char *wifi_ssid();
const char *wifi_pass();
const char *wifi_status();  // "starting...", "FAILED: ...", or "hotspot up at ..., N joined"

}  // namespace capture
