#pragma once
// T-Display-S3-Long pins, from the LilyGO T-Display-S3-Long pinout.
// UNVERIFIED against the schematic: confirm before relying on them.
namespace pins {
constexpr int lcd_cs = 12, lcd_sck = 17, lcd_d0 = 13, lcd_d1 = 18, lcd_d2 = 21, lcd_d3 = 14;
constexpr int lcd_rst = 16;           // shared with touch reset on the AXS15231B-touch revision
constexpr int backlight = 1;
constexpr int touch_sda = 15, touch_scl = 10, touch_int = 11;
constexpr int touch_rst_cst3530 = 2;  // touch reset on the CST3530 revision
constexpr int button_boot = 0;        // GPIO 21 is also QSPI D2: do NOT use as a button
}  // namespace pins

constexpr int PANEL_W = 180;  // native portrait
constexpr int PANEL_H = 640;
constexpr int UI_W = 640;     // landscape UI
constexpr int UI_H = 180;
