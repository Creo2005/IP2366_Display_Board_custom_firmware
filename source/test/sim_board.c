/* The rest of the board: keys, ADC, and a ST7789 that understands the real driver. */
#include "sim.h"
#include "board.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool sim_int = true, sim_down[3], sim_light, sim_fan;
int sim_key;
uint16_t sim_fb[172][320];
uint16_t sim_lit[172][320];
uint32_t sim_bytes;
static bool dc;
static uint8_t cmd, arg[4];
static int narg, x0, x1, y0, y1, cx, cy, half = -1;
static uint32_t spi_ns;
static int problems;

void sim_missing(int font, int code) { printf("FAIL: no glyph U+%04X in font %d\n", code, font); problems++; if (problems > 20) exit(1); }
void sim_overflow(const char *s, int a, int b, int l, int r) { printf("FAIL: \"%s\" %d..%d outside %d..%d\n", s, a, b, l, r); problems++; if (problems > 60) exit(1); }

uint32_t millis(void) { return sim_ms; }
void board_clock_init(void) {}
void board_systick_init(void) {}
void board_gpio_init(void) {}
void board_spi_init(void) {}
void board_i2c_init(void) {}
void board_adc_init(void) {}

bool sim_wakeable;
int sim_pulses;
static uint32_t en_ms;
static bool en;
void board_power_wake(bool high)
{
  static uint32_t end;
  if (high && !en) { if (sim_pulses && sim_ms - end < 1000) { printf("FAIL: a double press switches the chip off\n"); exit(1); } en_ms = sim_ms; }
  if (!high && en) { uint32_t t = sim_ms - en_ms; if (t < 200 || t > 1500) { printf("FAIL: EN pulse %u ms\n", t); exit(1); } sim_pulses++; end = sim_ms; if (sim_wakeable) sim_asleep = false; }
  en = high;
}

bool sim_esp;
void board_esp_power(bool on) { sim_esp = on; }

/* ESP8266: a line takes its real time at 19200 */
char sim_tx[2][256];
int sim_lines[2];
static uint32_t tx_end;
static char rx[1024];
static unsigned rx_in, rx_out;
void board_uart_init(void) {}
bool board_uart_busy(void) { return (int32_t)(sim_ms - tx_end) < 0; }
void board_uart_send(const char *d, uint16_t n)
{
  int k = d[1] == 'P', i; unsigned sum = 0, got;
  if (!sim_esp) { printf("FAIL: a line to an ESP that is off\n"); exit(1); }
  if (board_uart_busy() || n > BOARD_UART_LINE || d[0] != '$' || d[n - 1] != '\n' || d[n - 4] != '*') { printf("FAIL: bad line to the ESP\n"); exit(1); }
  for (i = 1; i < n - 4; i++) sum ^= (uint8_t)d[i];
  if (sscanf(d + n - 3, "%2X", &got) != 1 || got != sum) { printf("FAIL: checksum\n"); exit(1); }
  memcpy(sim_tx[k], d + 1, n - 5U); sim_tx[k][n - 5] = 0; sim_lines[k]++;
  tx_end = sim_ms + n * 10000U / 19200U + 1U;
}
void sim_rx_raw(const char *t) { while (*t) rx[rx_in++ % sizeof rx] = *t++; }
void sim_rx(const char *b)
{
  char s[80]; unsigned sum = 0; const char *p;
  for (p = b; *p; p++) sum ^= (uint8_t)*p;
  snprintf(s, sizeof s, "$%s*%02X\n", b, sum); sim_rx_raw(s);
}
bool board_uart_read(uint8_t *c) { if (rx_in == rx_out) return false; *c = (uint8_t)rx[rx_out++ % sizeof rx]; return true; }
void backlight_set(bool on) { if (on && !sim_light) memcpy(sim_lit, sim_fb, sizeof sim_fb); sim_light = on; }
void fan_set(bool on) { sim_fan = on; }
void torch_led_set(bool on) { (void)on; }
bool sw6236_irq_is_high(void) { return sim_int; }
void board_lcd_cs_set(bool h) { (void)h; }
void board_lcd_reset_set(bool h) { (void)h; }
void board_lcd_dc_set(bool d) { dc = d; }

/* W25Q128: programming only clears bits, erasing takes time, everything but the status is refused meanwhile */
#define NOR 0x1000000U
uint8_t *sim_nor;
bool sim_nor_there = true;
int sim_nor_erases;
static bool nor_on, nor_wel, nor_bad;
static uint32_t nor_n, nor_at, nor_busy;
static uint8_t nor_cmd, nor_page[256];
static bool nor_wait(void) { return (int32_t)(sim_ms - nor_busy) < 0; }
static void nor_fail(const char *t) { printf("FAIL: memory: %s, command %02X at %06X\n", t, nor_cmd, nor_at); exit(1); }
bool board_ext_flash_read_id(uint8_t id[3]) { bool ok = sim_nor_there && !nor_wait(); id[0] = ok ? 0xEF : 0xFF; id[1] = ok ? 0x40 : 0xFF; id[2] = ok ? 0x18 : 0xFF; return ok; }
void board_flash_select(bool on)
{
  if (on == nor_on) nor_fail("select twice");
  nor_on = on;
  if (on) { nor_n = 0; nor_bad = false; return; }
  if (nor_bad || nor_n == 0) return;
  if (nor_cmd == 6 && nor_n == 1) { nor_wel = true; return; }
  if (nor_cmd == 2 || nor_cmd == 0x20 || nor_cmd == 0xC7) { if (!nor_wel) nor_fail("no write enable"); nor_wel = false; }
  if (nor_cmd == 2) { uint32_t i, n = nor_n - 4; if (n > 256 || (nor_at & 255) + n > 256) nor_fail("page crossed");
    for (i = 0; i < n; i++) { if (sim_nor[nor_at + i] != 0xFF) nor_fail("written twice"); sim_nor[nor_at + i] &= nor_page[i]; } nor_busy = sim_ms + 1; }
  if (nor_cmd == 0x20) { if (nor_n != 4) nor_fail("address"); memset(sim_nor + (nor_at & ~4095U), 0xFF, 4096); sim_nor_erases++; nor_busy = sim_ms + 60; }
  if (nor_cmd == 0xC7) { memset(sim_nor, 0xFF, NOR); nor_busy = sim_ms + 60000; }
}
uint8_t board_flash_transfer(uint8_t v)
{
  if (!nor_on) nor_fail("not selected");
  if (++nor_n == 1) { nor_cmd = v; if (v != 5 && nor_wait()) nor_bad = true; if (nor_bad) nor_fail("used while busy"); nor_at = 0; return 0xFF; }
  if (nor_cmd == 5) return nor_wait() ? 1 : 0;
  if (nor_n <= 4) { nor_at = nor_at << 8 | v; if (nor_at >= NOR) nor_fail("address"); return 0xFF; }
  if (nor_cmd == 3) { if (nor_at + nor_n - 5 >= NOR) nor_fail("end"); return sim_nor[nor_at + nor_n - 5]; }
  if (nor_cmd == 2 && nor_n - 5 < 256) nor_page[nor_n - 5] = v;
  return 0xFF;
}
uint16_t sim_adc = 1825;         /* 30 C */
int sim_noise;
uint16_t adc_read_pa0(void)
{
  static uint32_t r = 1;
  r = r * 1103515245U + 12345U;
  if (sim_noise && (r >> 16) % 100 < 15) return r >> 30 ? 600 : 3300;
  if (sim_noise > 1) {             /* as recorded on the board: one sample in ten is off, one in a hundred is above 60 C */
    uint32_t h = (sim_ms ^ sim_ms >> 7) * 2654435761U >> 8;
    if (h % 100 == 0) return 600;
    if (h % 100 < 5) return 1600;
    if (h % 100 < 10) return 2500;
  }
  return sim_adc;
}

void board_spi_write8(uint8_t v)
{
  sim_bytes++;
  spi_ns += 400; if (spi_ns >= 1000000) { spi_ns -= 1000000; delay_ms(1); }
  if (!dc) { cmd = v; narg = 0; half = -1; if (v == 0x2C) { cx = x0; cy = y0; } return; }
  if (cmd == 0x2A || cmd == 0x2B) {
    arg[narg++ & 3] = v;
    if (narg == 4) { int a = arg[0] << 8 | arg[1], b = arg[2] << 8 | arg[3]; if (cmd == 0x2A) { x0 = a; x1 = b; } else { y0 = a - 34; y1 = b - 34; } }
  } else if (cmd == 0x2C) {
    if (half < 0) { half = v; return; }
    if (cx < 0 || cx > 319 || cy < 0 || cy > 171) { printf("FAIL: pixel %d,%d outside\n", cx, cy); exit(1); }
    sim_fb[cy][cx] = (uint16_t)(half << 8 | v); half = -1;
    if (++cx > x1) { cx = x0; if (++cy > y1) cy = y0; }
  }
}
void board_spi_write(const uint8_t *d, uint32_t n) { while (n--) board_spi_write8(*d++); }

void keys_init(void) { sim_key = 0; }
void keys_poll(void) {}
key_event_t key_get_event(void) { key_event_t e; delay_ms(1); sim_step(); e = (key_event_t)sim_key; sim_key = 0; return e; }
bool key_is_pressed(key_id_t k) { return sim_down[k]; }
bool keys_any_raw_pressed(void) { return sim_down[0] || sim_down[1] || sim_down[2]; }