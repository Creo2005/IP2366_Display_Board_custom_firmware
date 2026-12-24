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
bool board_ext_flash_read_id(uint8_t id[3]) { id[0] = 0xEF; id[1] = 0x40; id[2] = 0x18; return true; }
uint16_t adc_read_pa0(void) { return 1825; }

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