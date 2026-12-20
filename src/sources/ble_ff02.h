#pragma once
#include <stdint.h>
#include "core/ff02.h"
#include "core/telemetry.h"

namespace sources {

enum class BleState : uint8_t { NoDevice, Scanning, Connecting, Discovering, Subscribing, Live, Retry };

struct BlePeer {
  char name[28];
  char addr[18];
  uint8_t addr_type;
  int8_t rssi;
};

struct BleStatus {
  BleState state = BleState::NoDevice;
  char device[28] = "";
  char error[40] = "";
  int8_t rssi = 0;
  uint32_t packets = 0, frames = 0, bad_packets = 0, connects = 0;
  uint32_t age_ms = 0;        // since the last packet
  float pkts_per_s = 0, frames_per_s = 0;
  uint32_t decoded = 0;       // core::Ff02State::Field mask
  char log[6][64] = {};       // newest last; connection / discovery steps
};

// BLE central for the ScreenMate FF02 notify stream. A background task scans/connects/subscribes;
// notifications are queued and decoded on the caller's thread in poll().
class BleFf02 {
 public:
  void begin();                                    // init NimBLE, load the saved transmitter, start the radio task
  void poll(uint32_t now_ms, core::Telemetry &out);// decode queued packets; fills telemetry (fresh = link up and recent data)
  bool has_saved() const;
  void start_scan(bool clear = true);              // scan 10 s for the picker; clear = forget previously seen devices
  int peers(BlePeer *out, int max);                // snapshot of discovered devices, strongest first
  void select(const BlePeer &p);                   // choose + save a transmitter and connect
  void forget();                                   // drop the saved transmitter and disconnect
  BleStatus status() const;
  const core::Ff02State &decoded() const { return dec_.state(); }
  const core::Ff02Decoder &decoder() const { return dec_; }
  uint32_t ms_since_data(uint32_t now) const;

 private:
  core::Ff02Decoder dec_;
  uint32_t last_pkt_ms_ = 0, stat_ms_ = 0, stat_pk_ = 0, stat_fr_ = 0;
  float pps_ = 0, fps_ = 0;
};

}  // namespace sources
