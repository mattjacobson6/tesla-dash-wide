#include "touch.h"
#include <Arduino.h>
#include <Wire.h>
#include <lvgl.h>
#include "board_pins.h"
#include "core/options.h"

namespace hal {
namespace {

constexpr uint8_t ADDR = 0x58;
volatile bool irq_flag = false;
uint32_t errors = 0;
TouchPoint last;
lv_indev_drv_t indev_drv;

void IRAM_ATTR on_irq() { irq_flag = true; }

bool write_reg(const uint8_t *r, size_t n) {
  Wire.beginTransmission(ADDR);
  Wire.write(r, n);
  return Wire.endTransmission() == 0;
}

// Read one report. Returns false on bus/checksum error.
bool fetch(TouchPoint &tp) {
  static const uint8_t REPORT[4] = {0xD0, 0x07, 0x00, 0x00};
  static const uint8_t ACK[4] = {0xD0, 0x00, 0x02, 0xAB};
  uint8_t b[9];
  if (!write_reg(REPORT, 4)) return false;
  if (Wire.requestFrom((int)ADDR, 9) != 9) return false;
  for (int i = 0; i < 9; i++) b[i] = Wire.read();
  const int fingers = b[3] & 0x0F;
  if (fingers > 1) {  // single-touch UI: only the first record is needed, but checksum covers all
    return write_reg(ACK, 4), false;
  }
  uint16_t sum = 0x55;
  for (int i = 4; i < 4 + fingers * 5; i++) sum += b[i];
  const bool ok = sum == (uint16_t)(b[0] | (b[1] << 8));
  write_reg(ACK, 4);  // release the interrupt line
  if (!ok) return false;
  tp.down = false;
  if (b[2] == 0xFF && fingers == 1 && (b[8] >> 4) != 0) {
    tp.down = true;
    tp.x = b[4] | ((uint16_t)(b[7] & 0x0F) << 8);
    tp.y = b[5] | ((uint16_t)(b[7] & 0xF0) << 4);
  }
  return true;
}

void indev_read(lv_indev_drv_t *, lv_indev_data_t *d) {
  TouchPoint tp;
  if (touch_read(tp)) last = tp;
  d->state = last.down ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
  // Controller is assumed to report in panel-native portrait (180x640). Landscape is the inverse of
  // the display rotation: landscape (x, y) = (portrait y, 179 - portrait x).
  if (core::options().flip) {  // picture rotated 180 deg: landscape (x, y) = (639 - portrait y, portrait x)
    d->point.x = constrain(UI_W - 1 - (int)last.y, 0, UI_W - 1);
    d->point.y = constrain((int)last.x, 0, UI_H - 1);
  } else {
    d->point.x = constrain((int)last.y, 0, UI_W - 1);
    d->point.y = constrain(PANEL_W - 1 - (int)last.x, 0, UI_H - 1);
  }
}

}  // namespace

bool touch_init() {
  pinMode(pins::touch_int, INPUT_PULLUP);
  pinMode(pins::touch_rst_cst3530, OUTPUT);
  digitalWrite(pins::touch_rst_cst3530, HIGH);
  delay(5);
  digitalWrite(pins::touch_rst_cst3530, LOW);
  delay(10);
  digitalWrite(pins::touch_rst_cst3530, HIGH);
  delay(80);
  Wire.begin(pins::touch_sda, pins::touch_scl, 400000);
  Wire.beginTransmission(ADDR);
  if (Wire.endTransmission() != 0) return false;
  attachInterrupt(digitalPinToInterrupt(pins::touch_int), on_irq, FALLING);
  return true;
}

bool touch_read(TouchPoint &tp) {
  // The line idles high and is held low while a report is pending; poll it too in case an edge was missed.
  if (!irq_flag && digitalRead(pins::touch_int) == HIGH) return false;
  irq_flag = false;
  if (!fetch(tp)) {
    errors++;
    return false;
  }
  return true;
}

uint32_t touch_error_count() { return errors; }

void touch_register_lvgl() {
  lv_indev_drv_init(&indev_drv);
  indev_drv.type = LV_INDEV_TYPE_POINTER;
  indev_drv.read_cb = indev_read;
  lv_indev_drv_register(&indev_drv);
}

}  // namespace hal
