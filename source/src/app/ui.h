#ifndef UI_H
#define UI_H

#include "st7735.h"
#include <stdbool.h>
#include <stdint.h>

#define C_BG      RGB565(0, 4, 8)
#define C_TEXT    0xFFFFU
#define C_GRAY    RGB565(124, 142, 157)
#define C_LIGHT   RGB565(214, 220, 228)
#define C_DIM     RGB565(56, 66, 80)
#define C_ROW     RGB565(16, 20, 24)
#define C_LINE    RGB565(20, 24, 28)
#define C_TRACK   RGB565(24, 32, 41)
#define C_TEAL    RGB565(24, 210, 197)
#define C_YELLOW  RGB565(255, 213, 58)
#define C_GREEN   RGB565(91, 229, 125)
#define C_ORANGE  RGB565(255, 159, 66)
#define C_RED     RGB565(255, 82, 79)
#define C_TEAL_BG RGB565(8, 60, 57)
#define C_RED_BG  RGB565(74, 16, 24)
#define C_AREA    RGB565(62, 42, 20)

typedef enum { F_BIG, F_VAL, F_MID, F_HEAD, F_BOLD, F_TXT, F_SMALL, F_ICON, F_COUNT } font_id_t;
typedef enum { LEFT, CENTER, RIGHT } align_t;

/*
 * A region is a rectangle painted row by row from a list of items, so nothing flickers.
 * It is sent to the panel only when its content differs from what was painted there last time.
 * Coordinates are screen coordinates; items are clipped to the region; strings must live until ui_end().
 */
void ui_clear(uint16_t color);     /* new screen: fill it and forget all regions */
void ui_begin(uint8_t slot, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t bg);
int16_t ui_text(font_id_t font, int16_t x, int16_t base, align_t align, const char *text, uint16_t color);
void ui_box(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t radius, uint16_t color);
void ui_icon(char icon, int16_t x, int16_t y, uint16_t color);
/* Filled curve: one value per column, newest right; stamp changes when the values do. */
void ui_graph(int16_t x, int16_t y, int16_t w, int16_t h, const uint8_t *values, uint16_t head, uint8_t full, uint32_t stamp);
void ui_end(void);
int16_t ui_width(font_id_t font, const char *text);

/* The dial of the home screen, value 0..100; repaints only the changed arc. */
void ui_dial(uint8_t value, uint16_t color);

#endif