// Host-side renderer: draws the real HUD (src/ui/hud.cpp, src/ui/screens.cpp, the real fonts, the real LVGL config)
// into a 640x180 framebuffer and writes one PNG per demo scenario, plus the settings page and a contact sheet.
// No Arduino, no hardware. Build with tools/render/build.sh.
#include <lvgl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include "board_pins.h"
#include "sources/demo.h"
#include "ui/hud.h"
#include "ui/screens.h"

static uint16_t fb[UI_W * UI_H];

static void flush(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *px) {
  const int w = a->x2 - a->x1 + 1;
  for (int y = a->y1; y <= a->y2; y++)
    memcpy(&fb[y * UI_W + a->x1], &px[(y - a->y1) * w], w * 2);
  lv_disp_flush_ready(drv);
}

static uint32_t crc_table[256];
static uint32_t crc32(uint32_t c, const uint8_t *p, size_t n) {
  for (size_t i = 0; i < n; i++) c = crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
  return c;
}
static void be32(std::vector<uint8_t> &v, uint32_t x) { for (int s = 24; s >= 0; s -= 8) v.push_back((x >> s) & 0xFF); }
static void chunk(FILE *f, const char *type, const std::vector<uint8_t> &data) {
  std::vector<uint8_t> b;
  be32(b, (uint32_t)data.size());
  b.insert(b.end(), type, type + 4);
  b.insert(b.end(), data.begin(), data.end());
  uint32_t c = crc32(0xFFFFFFFF, b.data() + 4, b.size() - 4) ^ 0xFFFFFFFF;
  be32(b, c);
  fwrite(b.data(), 1, b.size(), f);
}
// Minimal PNG writer: RGB, stored (uncompressed) deflate blocks. The files are then recompressed by tools/render/png_pack.py.
static void write_png(const char *path, const uint8_t *rgb, int w, int h) {
  for (uint32_t n = 0; n < 256; n++) { uint32_t c = n; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >> 1) : c >> 1; crc_table[n] = c; }
  std::vector<uint8_t> raw;
  for (int y = 0; y < h; y++) { raw.push_back(0); raw.insert(raw.end(), rgb + y * w * 3, rgb + (y + 1) * w * 3); }
  std::vector<uint8_t> z = {0x78, 0x01};
  size_t pos = 0;
  uint32_t a = 1, b = 0;
  for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
  while (pos < raw.size()) {
    size_t n = raw.size() - pos > 65535 ? 65535 : raw.size() - pos;
    z.push_back(pos + n >= raw.size() ? 1 : 0);
    z.push_back(n & 0xFF); z.push_back(n >> 8); z.push_back(~n & 0xFF); z.push_back((~n >> 8) & 0xFF);
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    pos += n;
  }
  be32(z, (b << 16) | a);
  FILE *f = fopen(path, "wb");
  const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ih;
  be32(ih, w); be32(ih, h);
  ih.push_back(8); ih.push_back(2); ih.push_back(0); ih.push_back(0); ih.push_back(0);
  chunk(f, "IHDR", ih);
  chunk(f, "IDAT", z);
  chunk(f, "IEND", {});
  fclose(f);
}

static void to_rgb(const uint16_t *src, uint8_t *dst, int n) {
  for (int i = 0; i < n; i++) {
    const uint16_t p = src[i];
    dst[i * 3] = ((p >> 11) & 31) * 255 / 31;
    dst[i * 3 + 1] = ((p >> 5) & 63) * 255 / 63;
    dst[i * 3 + 2] = (p & 31) * 255 / 31;
  }
}

static uint32_t now_ms = 0;
static void settle(int ms) {  // advance LVGL time and let it redraw
  for (int t = 0; t < ms; t += 20) { now_ms += 20; lv_tick_inc(20); lv_timer_handler(); }
}

static std::string outdir = "out";
static std::vector<std::vector<uint8_t>> shots;
static std::vector<std::string> names;

static void grab(const std::string &name) {
  std::vector<uint8_t> rgb(UI_W * UI_H * 3);
  to_rgb(fb, rgb.data(), UI_W * UI_H);
  write_png((outdir + "/" + name + ".png").c_str(), rgb.data(), UI_W, UI_H);
  shots.push_back(rgb);
  names.push_back(name);
}

static std::string slug(const char *s) {
  std::string o;
  for (; *s; s++) o += (isalnum((unsigned char)*s) ? (char)tolower(*s) : '_');
  std::string r;
  for (char c : o) if (!(c == '_' && !r.empty() && r.back() == '_')) r += c;
  while (!r.empty() && r.back() == '_') r.pop_back();
  return r;
}

int main(int argc, char **argv) {
  if (argc > 1) outdir = argv[1];  // output directory (must exist)
  lv_init();
  static lv_disp_draw_buf_t db;
  static lv_color_t buf[UI_W * UI_H];
  lv_disp_draw_buf_init(&db, buf, nullptr, UI_W * UI_H);
  static lv_disp_drv_t drv;
  lv_disp_drv_init(&drv);
  drv.hor_res = UI_W; drv.ver_res = UI_H; drv.draw_buf = &db; drv.flush_cb = flush;
  lv_disp_drv_register(&drv);

  ui::ScreenCallbacks cbs{};
  ui::hud_init();          // same order as the firmware: HUD first, overlay pages on top
  ui::screens_init(cbs);
  ui::hud_set_battery_mode(2);
  settle(100);

  const int N = sources::DemoSource::count();
  for (int i = 0; i < N; i++) {
    sources::DemoSource d;
    core::Telemetry t;
    d.poll(0, t);
    for (int k = 0; k < i; k++) d.next(0);
    std::string cap = strchr(d.caption(), ' ') + 1;  // "3/19 Name  [auto]" -> "Name"
    if (cap.find("  [auto]") != std::string::npos) cap.erase(cap.find("  [auto]"));
    const std::string nm = slug(cap.c_str());
    char idx[8]; snprintf(idx, sizeof idx, "%02d_", i + 1);
    d.poll(100, t);
    for (int k = 0; k < 25; k++) { ui::hud_update(t); settle(20); }  // let fades settle; update each tick so the nag border can flash
    if (t.nag) {  // freeze on a frame where the hands-on border is lit (it is the only thing painted at pixel (2,2) here)
      for (int k = 0; k < 150 && fb[2 * UI_W + 2] == fb[90 * UI_W + 2]; k++) { ui::hud_update(t); settle(20); }
    }
    grab(idx + nm);
  }
  // settings page
  ui::settings_set_values(100, 40, 2);
  ui::diag_show(true);
  settle(300);
  grab(std::string("settings"));

  // contact sheet, 2 columns
  const int cols = 2, rows = ((int)shots.size() + 1) / 2, pad = 8;
  const int W = cols * UI_W + (cols + 1) * pad, H = rows * UI_H + (rows + 1) * pad;
  std::vector<uint8_t> sheet((size_t)W * H * 3, 24);
  for (size_t i = 0; i < shots.size(); i++) {
    const int ox = pad + (int)(i % cols) * (UI_W + pad), oy = pad + (int)(i / cols) * (UI_H + pad);
    for (int y = 0; y < UI_H; y++) memcpy(&sheet[((size_t)(oy + y) * W + ox) * 3], &shots[i][y * UI_W * 3], UI_W * 3);
  }
  write_png((outdir + "/sheet.png").c_str(), sheet.data(), W, H);
  printf("wrote %d screenshots\n", (int)shots.size());
  return 0;
}
