#include "st7735.h"
#include "board.h"
#include "project_config.h"

#pragma GCC optimize("O2")

static uint16_t g_x_offset = 0;
static uint16_t g_y_offset = 34;
static uint8_t g_madctl = 0x70;
static uint16_t g_width = SCREEN_WIDTH;
static uint16_t g_height = SCREEN_HEIGHT;
static uint8_t g_brightness_percent = 100;
static uint8_t g_color_buf[128];
static uint32_t g_wake_ms;

static void lcd_cs_low(void){ board_lcd_cs_set(false); }
static void lcd_cs_high(void){ board_lcd_cs_set(true); }
static void lcd_dc_cmd(void){ board_lcd_dc_set(false); }
static void lcd_dc_data(void){ board_lcd_dc_set(true); }

static void lcd_write8(uint8_t data)
{
  board_spi_write8(data);
}

static uint16_t apply_brightness(uint16_t color);

static void lcd_write_command(uint8_t cmd)
{
  lcd_cs_low();
  lcd_dc_cmd();
  lcd_write8(cmd);
  lcd_cs_high();
}

static void lcd_write_data8(uint8_t data)
{
  lcd_cs_low();
  lcd_dc_data();
  lcd_write8(data);
  lcd_cs_high();
}

static void lcd_write_color_repeat(uint16_t color, uint32_t count)
{
  uint32_t i;

  color = apply_brightness(color);
  for (i = 0; i < sizeof(g_color_buf); i += 2U) {
    g_color_buf[i] = (uint8_t)(color >> 8);
    g_color_buf[i + 1U] = (uint8_t)(color & 0xFF);
  }

  lcd_cs_low();
  lcd_dc_data();
  while (count > 0U) {
    uint32_t chunk_pixels = count;
    if (chunk_pixels > (sizeof(g_color_buf) / 2U)) {
      chunk_pixels = sizeof(g_color_buf) / 2U;
    }
    board_spi_write(g_color_buf, chunk_pixels * 2U);
    count -= chunk_pixels;
  }
  lcd_cs_high();
}

static void lcd_write_data_block(const uint8_t *buf, uint32_t len)
{
  lcd_cs_low();
  lcd_dc_data();
  board_spi_write(buf, len);
  lcd_cs_high();
}

void st7735_set_offsets(uint16_t x_offset, uint16_t y_offset){ g_x_offset = x_offset; g_y_offset = y_offset; }

static uint16_t apply_brightness(uint16_t color)
{
  uint8_t r;
  uint8_t g;
  uint8_t b;

  if (color == COLOR_BLACK || g_brightness_percent >= 100U) {
    return color;
  }
  r = (uint8_t)((color >> 11) & 0x1FU);
  g = (uint8_t)((color >> 5) & 0x3FU);
  b = (uint8_t)(color & 0x1FU);
  r = (uint8_t)(((uint16_t)r * g_brightness_percent) / 100U);
  g = (uint8_t)(((uint16_t)g * g_brightness_percent) / 100U);
  b = (uint8_t)(((uint16_t)b * g_brightness_percent) / 100U);
  return (uint16_t)(((uint16_t)r << 11) | ((uint16_t)g << 5) | b);
}

void st7735_set_brightness(uint8_t percent)
{
  if (percent < 20U) percent = 20U;
  if (percent > 100U) percent = 100U;
  g_brightness_percent = percent;
}

void st7735_set_rotation(uint8_t mode)
{
  g_madctl = (mode & 0x02U) ? 0xA0 : 0x70;
  g_x_offset = 0;
  g_y_offset = 34;
  g_width = SCREEN_WIDTH;
  g_height = SCREEN_HEIGHT;
  lcd_write_command(0x36);
  lcd_write_data8(g_madctl);
}

static void st7735_set_window(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
  uint8_t data[4];
  uint16_t x0 = (uint16_t)(x + g_x_offset);
  uint16_t x1 = (uint16_t)(x0 + w - 1U);
  uint16_t y0 = (uint16_t)(y + g_y_offset);
  uint16_t y1 = (uint16_t)(y0 + h - 1U);

  lcd_write_command(0x2A);
  data[0] = (uint8_t)(x0 >> 8); data[1] = (uint8_t)x0; data[2] = (uint8_t)(x1 >> 8); data[3] = (uint8_t)x1;
  lcd_write_data_block(data, 4);

  lcd_write_command(0x2B);
  data[0] = (uint8_t)(y0 >> 8); data[1] = (uint8_t)y0; data[2] = (uint8_t)(y1 >> 8); data[3] = (uint8_t)y1;
  lcd_write_data_block(data, 4);

  lcd_write_command(0x2C);
}

void st7735_sleep(void)
{
  backlight_set(false);
  lcd_write_command(0x28);
  delay_ms(20);
  lcd_write_command(0x10);
  delay_ms(120);
}

void st7735_wake(void)
{
  lcd_write_command(0x11);
  g_wake_ms = millis();
  delay_ms(6);
}

void st7735_show(void)
{
  uint32_t passed = millis() - g_wake_ms;

  if (passed < 121U) delay_ms(121U - passed);
  lcd_write_command(0x29);
  backlight_set(true);
}

void st7735_init(void)
{
  static const uint8_t porch[] = {0x0C, 0x0C, 0x00, 0x33, 0x33};
  static const uint8_t pwr_d0[] = {0xA4, 0xA1};
  static const uint8_t gamma_p[] = {
    0xF0, 0x00, 0x04, 0x04, 0x04, 0x05, 0x29,
    0x33, 0x3E, 0x38, 0x12, 0x12, 0x28, 0x30
  };
  static const uint8_t gamma_n[] = {
    0xF0, 0x07, 0x0A, 0x0D, 0x0B, 0x07, 0x28,
    0x33, 0x3E, 0x36, 0x14, 0x14, 0x29, 0x32
  };

  board_lcd_reset_set(true);
  delay_ms(20);
  board_lcd_reset_set(false);
  delay_ms(120);
  board_lcd_reset_set(true);
  delay_ms(120);

  lcd_write_command(0x11);
  delay_ms(120);

  st7735_set_rotation(1);

  lcd_write_command(0x3A); lcd_write_data8(0x55);
  lcd_write_command(0xB2); lcd_write_data_block(porch, sizeof(porch));
  lcd_write_command(0xB7); lcd_write_data8(0x35);
  lcd_write_command(0xBB); lcd_write_data8(0x35);
  lcd_write_command(0xC0); lcd_write_data8(0x2C);
  lcd_write_command(0xC2); lcd_write_data8(0x01);
  lcd_write_command(0xC3); lcd_write_data8(0x13);
  lcd_write_command(0xC4); lcd_write_data8(0x20);
  lcd_write_command(0xC6); lcd_write_data8(0x0F);
  lcd_write_command(0xD0); lcd_write_data_block(pwr_d0, sizeof(pwr_d0));
  lcd_write_command(0xD6); lcd_write_data8(0xA1);
  lcd_write_command(0xE0); lcd_write_data_block(gamma_p, sizeof(gamma_p));
  lcd_write_command(0xE1); lcd_write_data_block(gamma_n, sizeof(gamma_n));

  lcd_write_command(0x21);
  lcd_write_command(0x29);
  delay_ms(20);
  st7735_fill_screen(COLOR_BLACK);
}

void st7735_reinit(void)
{
  st7735_init();
  backlight_set(true);
}

void st7735_fill_screen(uint16_t color){ st7735_fill_rect(0, 0, g_width, g_height, color); }

void st7735_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
  if ((x >= g_width) || (y >= g_height) || (w == 0U) || (h == 0U)) return;
  if ((x + w) > g_width) w = (uint16_t)(g_width - x);
  if ((y + h) > g_height) h = (uint16_t)(g_height - y);
  st7735_set_window(x, y, w, h);
  lcd_write_color_repeat(color, (uint32_t)w * h);
}

uint16_t st7735_dim(uint16_t color){ return apply_brightness(color); }

void st7735_begin(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
  st7735_set_window(x, y, w, h);
  lcd_cs_low();
  lcd_dc_data();
}

void st7735_row(uint16_t *pixels, uint16_t count)
{
  uint16_t i;

  for (i = 0U; i < count; ++i) {
    pixels[i] = (uint16_t)((pixels[i] << 8) | (pixels[i] >> 8));
  }
  board_spi_write((const uint8_t *)pixels, (uint32_t)count * 2U);
}

void st7735_end(void){ lcd_cs_high(); }