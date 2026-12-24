#ifndef ST7735_H
#define ST7735_H

#include <stdbool.h>
#include <stdint.h>

#define RGB565(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define COLOR_BLACK 0x0000U

void st7735_init(void);
void st7735_sleep(void);      /* dark; the panel keeps its picture */
void st7735_wake(void);       /* still dark, but may be painted */
void st7735_show(void);       /* light on, after st7735_wake() */
void st7735_set_rotation(uint8_t mode);
void st7735_set_brightness(uint8_t percent);
void st7735_fill_screen(uint16_t color);
void st7735_fill_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);

/* Streaming: begin a window, send its rows (already dimmed; the row is byte-swapped in place), end. */
uint16_t st7735_dim(uint16_t color);
void st7735_begin(uint16_t x, uint16_t y, uint16_t w, uint16_t h);
void st7735_row(uint16_t *pixels, uint16_t count);
void st7735_end(void);

#endif