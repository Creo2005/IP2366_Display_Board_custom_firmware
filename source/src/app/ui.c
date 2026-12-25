#include "ui.h"

#pragma GCC optimize("O2")

#include "board.h"
#include <string.h>
#ifdef SIM
#include "sim.h"
#endif

typedef struct {
  uint16_t code;
  uint16_t at;
  uint8_t w;
  uint8_t h;
  int8_t x;
  int8_t y;       /* top above the baseline */
  uint16_t adv;   /* 1/16 px */
} glyph_t;

#include "font.h"

typedef enum { ITEM_TEXT, ITEM_BOX, ITEM_GRAPH } item_kind_t;

typedef struct {
  uint8_t kind;
  uint8_t font;       /* or the radius of a box, or the full scale of a graph */
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
  uint16_t color;
  uint16_t head;
  const void *data;
} item_t;

#define MAX_ITEMS 16U
#define MAX_SLOTS 16U

static item_t g_items[MAX_ITEMS];
static uint8_t g_count;
static uint8_t g_slot;
static int16_t g_x, g_y, g_w, g_h;
static uint16_t g_bg;
static uint32_t g_hash;
static uint32_t g_seen[MAX_SLOTS];
static uint16_t g_line[SCREEN_WIDTH];
static int16_t g_dial = -1;
static uint16_t g_dial_color;

static uint16_t mix(uint32_t bg, uint32_t fg, uint32_t a)   /* a 0..32 */
{
  bg = (bg | (bg << 16)) & 0x07E0F81FUL;
  fg = (fg | (fg << 16)) & 0x07E0F81FUL;
  bg = (bg + (((fg - bg) * a) >> 5)) & 0x07E0F81FUL;
  return (uint16_t)(bg | (bg >> 16));
}

static uint32_t root(uint32_t v)
{
  uint32_t r = 0U;
  uint32_t b;

  for (b = 1UL << (v < 0x40000UL ? 16 : 24); b != 0U; b >>= 2) {
    if (v >= r + b) {
      v -= r + b;
      r = (r >> 1) + b;
    } else {
      r >>= 1;
    }
  }
  return r;
}

static void hash(uint32_t v)
{
  g_hash = (g_hash ^ v) * 16777619UL;
  g_hash ^= g_hash >> 15;
}

static uint16_t next_code(const char **text)
{
  const uint8_t *p = (const uint8_t *)*text;
  uint16_t c = p[0];

  if (c < 0x80U) {
    *text += 1;
  } else if (c < 0xE0U) {
    c = (uint16_t)(((c & 0x1FU) << 6) | (p[1] & 0x3FU));
    *text += 2;
  } else {
    c = (uint16_t)(((c & 0x0FU) << 12) | ((p[1] & 0x3FU) << 6) | (p[2] & 0x3FU));
    *text += 3;
  }
  return c;
}

static const glyph_t *find(uint8_t font, uint16_t code)
{
  uint16_t a = k_first[font];
  uint16_t b = (uint16_t)(k_first[font + 1U] - 1U);

  while (a < b) {
    uint16_t m = (uint16_t)((a + b) >> 1);
    if (k_glyphs[m].code < code) a = (uint16_t)(m + 1U);
    else b = m;
  }
#ifdef SIM
  if (k_glyphs[a].code != code) sim_missing(font, code);
#endif
  return &k_glyphs[a];
}

int16_t ui_width(font_id_t font, const char *text)
{
  uint32_t w = 0U;

  while (*text != '\0') w += find((uint8_t)font, next_code(&text))->adv;
  return (int16_t)((w + 8U) >> 4);
}

void ui_clear(uint16_t color)
{
  memset(g_seen, 0, sizeof(g_seen));
  g_dial = -1;
  st7735_fill_screen(color);
}

void ui_begin(uint8_t slot, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t bg)
{
  g_slot = slot;
  g_x = x;
  g_y = y;
  g_w = w;
  g_h = h;
  g_bg = bg;
  g_count = 0U;
  g_hash = 2166136261UL;
  hash(bg);
  hash(((uint32_t)(uint16_t)x << 16) | (uint16_t)w);
}

static void add(uint8_t kind, uint8_t font, int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color, uint16_t head, const void *data)
{
  item_t *it;

#ifdef SIM
  if (g_count >= MAX_ITEMS || g_slot >= MAX_SLOTS) sim_missing(99, g_slot);
  if (kind == ITEM_TEXT && font != F_ICON && color == g_bg + 0U) sim_missing(98, color);
  if (kind == ITEM_TEXT && color == 0U) sim_missing(97, 0);
#endif
  if (g_count >= MAX_ITEMS) return;
  it = &g_items[g_count++];
  it->kind = kind;
  it->font = font;
  it->x = x;
  it->y = y;
  it->w = w;
  it->h = h;
  it->color = st7735_dim(color);
  it->head = head;
  it->data = data;
  hash(((uint32_t)(uint16_t)x << 16) | (uint16_t)y);
  hash(((uint32_t)(uint16_t)w << 16) | (uint16_t)h);
  hash(((uint32_t)color << 16) | ((uint32_t)kind << 8) | font);
}

int16_t ui_text(font_id_t font, int16_t x, int16_t base, align_t align, const char *text, uint16_t color)
{
  int16_t w = ui_width(font, text);
  const char *p;

  if (align == CENTER) x = (int16_t)(x - w / 2);
  if (align == RIGHT) x = (int16_t)(x - w);
#ifdef SIM
  if (x < g_x || x + w > g_x + g_w) sim_overflow(text, x, x + w, g_x, g_x + g_w);
#endif
  add(ITEM_TEXT, (uint8_t)font, x, base, w, 0, color, 0U, text);
  for (p = text; *p != '\0'; ++p) hash((uint8_t)*p);
  return (int16_t)(x + w);
}

void ui_box(int16_t x, int16_t y, int16_t w, int16_t h, uint8_t radius, uint16_t color)
{
  add(ITEM_BOX, radius, x, y, w, h, color, 0U, 0);
}

void ui_icon(char icon, int16_t x, int16_t y, uint16_t color)
{
  static char buf[2][2];               /* two icons side by side in one part */
  char *text = buf[g_count & 1U];

  text[0] = icon;
  add(ITEM_TEXT, F_ICON, x, y, 0, 0, color, 0U, text);
  hash((uint8_t)icon);
}

void ui_graph(int16_t x, int16_t y, int16_t w, int16_t h, const uint8_t *values, uint16_t head, uint8_t full, uint32_t stamp)
{
  add(ITEM_GRAPH, full, x, y, w, h, C_ORANGE, head, values);
  hash(stamp);
}

static void row_text(const item_t *it, int16_t y)
{
  const char *p = (const char *)it->data;
  uint32_t x16 = ((uint32_t)(uint16_t)it->x << 4) + 8U;

  while (*p != '\0') {
    const glyph_t *g = find(it->font, next_code(&p));
    int16_t row = (int16_t)(y - (it->y - g->y));

    if (row >= 0 && row < g->h) {
      int16_t x = (int16_t)((int16_t)(x16 >> 4) + g->x - g_x);
      uint32_t n = (uint32_t)row * g->w;
      const uint8_t *bits = &k_bits[g->at];
      uint8_t i;

      for (i = 0U; i < g->w; ++i, ++n, ++x) {
        uint8_t v = bits[n >> 1];
        v = (n & 1U) ? (v & 15U) : (v >> 4);
        if (v != 0U && x >= 0 && x < g_w) {
          g_line[x] = v == 15U ? it->color : mix(g_line[x], it->color, (uint32_t)(v * 35U) >> 4);
        }
      }
    }
    x16 += g->adv;
  }
}

static void row_box(const item_t *it, int16_t y)
{
  int16_t r = it->font;
  int16_t dy = -1;       /* rows into the corner zone, counted from its centre */
  int16_t from;
  int16_t to;
  int16_t i;

  if (y < it->y || y >= it->y + it->h) return;
  if (y < it->y + r) dy = (int16_t)(it->y + r - 1 - y);
  else if (y >= it->y + it->h - r) dy = (int16_t)(y - (it->y + it->h - r));
  /* everything but the round corners is plain colour */
  from = (int16_t)(it->x - g_x + (dy >= 0 ? r : 0));
  to = (int16_t)(it->x - g_x + it->w - (dy >= 0 ? r : 0));
  if (from < 0) from = 0;
  if (to > g_w) to = g_w;
  for (i = from; i < to; ++i) g_line[i] = it->color;
  if (dy < 0) return;
  for (i = 0; i < r; ++i) {
    int16_t dx = (int16_t)(r - 1 - i);
    int32_t d = (int32_t)root((uint32_t)((2 * dx + 1) * (2 * dx + 1) + (2 * dy + 1) * (2 * dy + 1)) * 64U);  /* 1/16 px */
    int32_t c = r * 16 + 8 - d;
    uint32_t a = c <= 0 ? 0U : (c >= 16 ? 32U : (uint32_t)c * 2U);
    int16_t left = (int16_t)(it->x - g_x + i);
    int16_t right = (int16_t)(it->x - g_x + it->w - 1 - i);

    if (left >= 0 && left < g_w) g_line[left] = mix(g_line[left], it->color, a);
    if (right >= 0 && right < g_w && right != left) g_line[right] = mix(g_line[right], it->color, a);
  }
}

static int16_t graph_y(const item_t *it, int16_t i)
{
  const uint8_t *v = (const uint8_t *)it->data;
  uint16_t k = (uint16_t)(it->head + (uint16_t)i);
  uint32_t value;

  if (k >= (uint16_t)it->w) k = (uint16_t)(k - (uint16_t)it->w);
  value = v[k] > it->font ? it->font : v[k];
  return (int16_t)(it->y + it->h - 1 - (int16_t)(value * (uint32_t)(it->h - 1) / it->font));
}

static void row_graph(const item_t *it, int16_t y)
{
  uint16_t area = st7735_dim(C_AREA);
  int16_t last = graph_y(it, 0);
  int16_t i;

  if (y < it->y - 1 || y >= it->y + it->h) return;
  for (i = 0; i < it->w; ++i) {
    int16_t now = graph_y(it, i);
    int16_t top = now < last ? now : last;
    int16_t low = now < last ? last : now;

    if (y >= top - 1 && y <= low) g_line[it->x + i - g_x] = it->color;
    else if (y > low) g_line[it->x + i - g_x] = area;
    last = now;
  }
}

void ui_end(void)
{
  uint16_t bg = st7735_dim(g_bg);
  int16_t y;
  int16_t i;
  uint8_t k;

  if (g_hash == 0U) g_hash = 1U;
  if (g_seen[g_slot] == g_hash) return;
  g_seen[g_slot] = g_hash;

  st7735_begin((uint16_t)g_x, (uint16_t)g_y, (uint16_t)g_w, (uint16_t)g_h);
  for (y = g_y; y < g_y + g_h; ++y) {
    for (i = 0; i < g_w; ++i) g_line[i] = bg;
    for (k = 0U; k < g_count; ++k) {
      const item_t *it = &g_items[k];
      if (it->kind == ITEM_TEXT) row_text(it, y);
      else if (it->kind == ITEM_BOX) row_box(it, y);
      else row_graph(it, y);
    }
    st7735_row(g_line, (uint16_t)g_w);
    keys_poll();         /* a press during a long repaint must not get lost */
  }
  st7735_end();
}

/* ---- dial: centre 88,101, radii 72 and 59, from 140 to 400 degrees. Drawing taken from our ATORCH ui.h. ---- */

#define DIAL_X 88
#define DIAL_Y 101
#define RO (72 * 16)
#define RI (59 * 16)
#define MID ((RO + RI) / 2)
#define CR ((RO - RI) / 2)

static int32_t cap(int32_t dx, int32_t dy, int32_t px, int32_t py)
{
  int32_t qx = dx * 16 - px;
  int32_t qy = dy * 16 - py;
  int32_t z = qx * qx + qy * qy;
  int32_t w;

  if (z >= (CR + 8) * (CR + 8)) return 0;
  if (z < (CR - 8) * (CR - 8)) return 16;
  w = CR + 8 - (int32_t)root((uint32_t)z);
  return w > 16 ? 16 : w;
}

static bool between(int32_t x, int32_t y, const int16_t *a, const int16_t *b, bool wide)
{
  bool p = (int32_t)a[0] * y - (int32_t)a[1] * x >= 0;
  bool q = x * b[1] - y * b[0] >= 0;
  return wide ? (p || q) : (p && q);
}

static void dial_part(uint8_t value, uint16_t color, int16_t x0, int16_t y0, int16_t x1, int16_t y1)
{
  const int16_t *s = k_dial[0];
  const int16_t *e = k_dial[100];
  const int16_t *v = k_dial[value];
  bool wide = value > 69U;                /* more than 180 degrees */
  uint16_t bg = st7735_dim(C_BG);
  uint16_t track = st7735_dim(C_TRACK);
  int16_t y;

  color = st7735_dim(color);
  for (y = y0; y <= y1; ++y) {
    int32_t dy = y - DIAL_Y;
    int32_t m = 73 * 73 - dy * dy;
    int32_t k = 58 * 58 - dy * dy;
    int16_t out;
    int16_t in;
    uint8_t side;

    if (m < 0) continue;
    out = (int16_t)root((uint32_t)m);
    in = k > 0 ? (int16_t)root((uint32_t)k) : -1;
    for (side = 0U; side < 2U; ++side) {
      int16_t a = (int16_t)(DIAL_X + (side ? in : -out));
      int16_t b = (int16_t)(DIAL_X + (side ? out : (in < 0 ? out : -in)));
      int16_t x;

      if (side && in < 0) break;
      if (a < x0) a = x0;
      if (b > x1) b = x1;
      if (a > b) continue;
      for (x = a; x <= b; ++x) {
        int32_t dx = x - DIAL_X;
        int32_t d2 = dx * dx + dy * dy;
        int32_t c;
        int32_t t;
        int32_t u = 0;
        uint16_t col = track;

        /* near an edge the distance to it is (d*d-R*R)/2R, no square root */
        if (d2 >= 61 * 61 && d2 <= 71 * 71) c = 16;
        else if (d2 * 256 < MID * MID) c = 8 + (d2 * 256 - RI * RI) / (2 * RI);
        else c = 8 - (d2 * 256 - RO * RO) / (2 * RO);
        if (c < 0) c = 0;
        if (c > 16) c = 16;

        t = (c != 0 && between(dx, dy, s, e, true)) ? c : 0;
        if (t == 0) {
          t = cap(dx, dy, s[0], s[1]);
          if (t < 16) {
            int32_t w = cap(dx, dy, e[0], e[1]);
            if (w > t) t = w;
          }
        }
        if (value != 0U && t != 0) {
          if (c != 0 && between(dx, dy, s, v, wide)) u = 16;
          else {
            int32_t w = cap(dx, dy, s[0], s[1]);
            u = cap(dx, dy, v[0], v[1]);
            if (w > u) u = w;
          }
          col = u == 16 ? color : mix(track, color, (uint32_t)u * 2U);
        }
        g_line[x - a] = t == 16 ? col : mix(bg, col, (uint32_t)t * 2U);
      }
      st7735_begin((uint16_t)a, (uint16_t)y, (uint16_t)(b - a + 1), 1U);
      st7735_row(g_line, (uint16_t)(b - a + 1));
      st7735_end();
    }
    keys_poll();
  }
}

void ui_dial(uint8_t value, uint16_t color)
{
  uint8_t a;
  uint8_t b;

  if (value > 100U) value = 100U;
  if (g_dial == value && g_dial_color == color) return;
  if (g_dial < 0 || g_dial_color != color || g_dial == 0 || value == 0U) {
    dial_part(value, color, 14, 28, 162, 152);
  } else {
    a = g_dial < value ? (uint8_t)g_dial : value;
    b = g_dial < value ? value : (uint8_t)g_dial;
    while (a < b) {
      uint8_t q = (uint8_t)(a + 6U < b ? a + 6U : b);
      int16_t ax = k_dial[a][0], ay = k_dial[a][1], bx = k_dial[q][0], by = k_dial[q][1];
      int16_t lx = ax < bx ? ax : bx, hx = ax < bx ? bx : ax, ly = ay < by ? ay : by, hy = ay < by ? by : ay;

      dial_part(value, color, (int16_t)(DIAL_X + (lx >> 4) - 10), (int16_t)(DIAL_Y + (ly >> 4) - 10),
                (int16_t)(DIAL_X + (hx >> 4) + 10), (int16_t)(DIAL_Y + (hy >> 4) + 10));
      a = q;
    }
  }
  g_dial = value;
  g_dial_color = color;
}