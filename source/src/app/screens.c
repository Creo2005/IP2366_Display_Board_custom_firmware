#include "app.h"
#include "journal.h"
#include "ui.h"
#include "project_config.h"
#include <string.h>

/* English first, Ukrainian second. design/fonts.py takes the characters from the strings in this file;
   lines marked with H or S also go to the HEAD or SMALL font. */
#define T(en, uk) (g_uk ? (uk) : (en))

static bool g_uk;
static uint8_t g_wifi;
static uint8_t g_fan;
static uint8_t g_screen = 0xFFU;
static uint8_t g_lang = 0xFFU;

/* ---- text building ---- */

static char *put_str(char *p, const char *s)
{
  while (*s != '\0') *p++ = *s++;
  *p = '\0';
  return p;
}

static char *put_num(char *p, uint32_t v, uint8_t digits, uint8_t dec)
{
  char b[12];
  uint8_t n = 0U;

  do {
    b[n++] = (char)('0' + v % 10U);
    v /= 10U;
  } while (v != 0U || n < digits || n <= dec);
  while (n != 0U) {
    if (n == dec) *p++ = '.';
    *p++ = b[--n];
  }
  *p = '\0';
  return p;
}

static char *put_time(char *p, uint32_t minutes)
{
  if (minutes < 60U) return put_str(put_num(p, minutes, 1U, 0U), T(" min", " хв"));
  p = put_str(put_num(p, minutes / 60U, 1U, 0U), T("h ", "г "));
  return put_str(put_num(p, minutes % 60U, 1U, 0U), T("m", "хв"));
}

static char *put_amp_hours(char *p, uint32_t mah)
{
  p = mah >= 100000UL ? put_num(p, (mah + 50U) / 100U, 1U, 1U) : put_num(p, (mah + 5U) / 10U, 1U, 2U);
  return put_str(p, T(" Ah", " А·г"));
}

static void put_temp(char *p, int16_t c10, bool valid)
{
  int16_t c = (int16_t)((c10 + (c10 < 0 ? -5 : 5)) / 10);

  if (!valid) {
    (void)put_str(p, "--");
    return;
  }
  if (c < 0) {
    p = put_str(p, "-");
    c = (int16_t)-c;
  }
  p = put_num(p, (uint32_t)c, 1U, 0U);
  (void)put_str(p, " °C");
}

/* ---- shared parts ---- */

static const char *state_text(const app_t *app, uint16_t *color)
{
  switch (app->state) {
    case STATE_CHARGING: *color = C_TEAL; return T("Charging", "Заряд");
    case STATE_CHARGED: *color = C_GREEN; return T("Charged", "Заряджено");
    case STATE_DISCHARGING: *color = C_ORANGE; return T("Discharging", "Розряд");
    case STATE_CONNECTED: *color = C_TEAL; return T("Connected", "Під'єднано");
    case STATE_BLOCKED: *color = C_RED; return T("Charging off", "Заряд вимкнено");
    case STATE_NO_OUTPUT: *color = C_ORANGE; return T("Output off", "Вихід вимкнено");
    case STATE_ASLEEP: *color = C_GRAY; return T("Asleep", "Сон");
    default: *color = C_GRAY; return T("Standby", "Очікування");
  }
}

static const char *protocol(const app_t *app)
{
  switch (app->m.fast_charge) {
    case 1U: case 3U: return "PD";
    case 2U: case 4U: return "QC";
    default: return 0;
  }
}

static void header(const char *title, uint16_t color, uint8_t page, const char *proto)
{
  uint8_t i;
  int16_t end = g_wifi != 0U ? 292 : 312;       /* the icons start here */

  if (g_fan != 0U) end = (int16_t)(end - 21);
  ui_begin(0U, 0, 0, end, 22, C_BG);
  (void)ui_text(F_BOLD, 8, 16, LEFT, title, color);
  for (i = 0U; i < 4U; ++i) ui_box((int16_t)(142 + 12 * i), 9, 5, 5, 2U, i == page ? C_TEAL : C_DIM);
  if (proto != 0) {
    int16_t w = (int16_t)(ui_width(F_BOLD, proto) + 12);
    int16_t right = end == 312 ? end : (int16_t)(end - 4);
    ui_box((int16_t)(right - w), 2, w, 18, 5U, C_TRACK);
    (void)ui_text(F_BOLD, (int16_t)(right - 6), 16, RIGHT, proto, C_TEAL);
  }
  ui_end();

  /* a part of its own: the fan turns without repainting the rest */
  ui_begin(15U, end, 0, (int16_t)(320 - end), 22, C_BG);
  if (g_fan != 0U) ui_icon((char)('0' + g_fan), (int16_t)(end + 1), 2, C_TEAL);
  if (g_wifi != 0U) ui_icon('w', 295, 4, g_wifi == 2U ? C_TEAL : C_GRAY);
  ui_end();
}

/* ---- home ---- */

static void home(const app_t *app)
{
  static const uint16_t bar[] = {C_YELLOW, C_GREEN, C_ORANGE};
  const char *label[3];
  const char *unit[3];
  const char *state;
  uint16_t color;
  char buf[40];
  char *p;
  int16_t w;
  int16_t x;
  uint8_t i;
  bool on = app->state != STATE_ASLEEP;

  state = state_text(app, &color);
  header(state, color, 0U, protocol(app));
  if (app->state == STATE_STANDBY || app->state == STATE_ASLEEP) color = C_TEAL;
  ui_dial(app->known ? app->percent : 0U, color);

  ui_begin(1U, 46, 62, 85, 19, C_BG);
  if (app->m.hot) (void)ui_text(F_TXT, 88, 76, CENTER, T("Hot", "Перегрів"), C_ORANGE);
  else (void)ui_text(F_TXT, 88, 76, CENTER, T("Battery", "Акумулятор"), C_GRAY);
  ui_end();

  (void)put_num(buf, app->percent, 1U, 0U);
  w = ui_width(F_BIG, buf);
  x = (int16_t)(88 - (w + ui_width(F_MID, "%") + 2) / 2);
  ui_begin(2U, 36, 81, 105, 36, C_BG);
  if (app->known) {
    (void)ui_text(F_BIG, x, 113, LEFT, buf, C_TEXT);
    (void)ui_text(F_MID, (int16_t)(x + w + 2), 113, LEFT, "%", color);
  } else {
    (void)ui_text(F_VAL, 88, 108, CENTER, "--", C_TEXT);
  }
  ui_end();

  buf[0] = '\0';
  if (!app->known) {
    (void)put_str(buf, T("Wake: S2, USB-C", "Розбудити: S2, USB-C"));     /* what wakes the power board */
  } else if (app->state == STATE_NO_OUTPUT) {
    /* after the battery was disconnected the chip gives nothing until it has seen a charger */
    if (app->s.chip.output_en) (void)put_str(buf, T("Connect a charger", "Під'єднай зарядне"));
  } else if (app->state == STATE_CHARGING && app->minutes_left != 0xFFFFU && app->minutes_left != 0U) {
    (void)put_time(put_str(buf, T("Full in ", "До повного ")), app->minutes_left);
  } else if (app->state == STATE_DISCHARGING && app->minutes_left != 0xFFFFU) {
    (void)put_time(put_str(buf, T("Left ", "Вистачить ")), app->minutes_left);
  } else if (app->session_dir != 0) {
    p = put_amp_hours(buf, app->session_mah);
    p = put_str(p, T(" in ", " за "));
    (void)put_time(p, app->session_ms / 60000UL);
  }
  ui_begin(3U, 4, 153, 168, 19, C_BG);
  (void)ui_text(F_BOLD, 88, 166, CENTER, buf, C_LIGHT);
  ui_end();

  label[0] = T("Voltage", "Напруга"); unit[0] = T("V", "В");
  label[1] = T("Current", "Струм"); unit[1] = T("A", "А");
  label[2] = T("Power", "Потужність"); unit[2] = T("W", "Вт");
  for (i = 0U; i < 3U; ++i) {
    int16_t y = (int16_t)(27 + 49 * i);
    if (!on) (void)put_str(buf, "--");
    else if (i == 0U) (void)put_num(buf, (app->m.vbat_mv + 5UL) / 10UL, 1U, 2U);
    else if (i == 1U) (void)put_num(buf, (app->m.ibat_ma + 5UL) / 10UL, 1U, 2U);
    else (void)put_num(buf, (app->power_mw + 50UL) / 100UL, 1U, 1U);
    ui_begin((uint8_t)(4U + i), 186, (int16_t)(y - 5), 126, 46, C_BG);
    if (i != 0U) ui_box(186, (int16_t)(y - 5), 126, 1, 0U, C_LINE);
    ui_box(186, y, 4, 40, 2U, bar[i]);
    (void)ui_text(F_TXT, 198, (int16_t)(y + 11), LEFT, label[i], C_GRAY);
    (void)ui_text(F_BOLD, 310, (int16_t)(y + 11), RIGHT, unit[i], bar[i]);
    (void)ui_text(F_VAL, 198, (int16_t)(y + 38), LEFT, buf, C_TEXT);
    ui_end();
  }
}

/* ---- details ---- */

static void card_row(uint8_t slot, int16_t x, uint8_t row, const char *label, const char *value)
{
  ui_begin(slot, x, (int16_t)(51 + 20 * row), 151, 20, C_ROW);
  (void)ui_text(F_TXT, (int16_t)(x + 8), (int16_t)(66 + 20 * row), LEFT, label, C_GRAY);
  (void)ui_text(F_BOLD, (int16_t)(x + 144), (int16_t)(66 + 20 * row), RIGHT, value, C_TEXT);
  ui_end();
}

static void card(uint8_t slot, int16_t x, const char *title, uint16_t color)
{
  ui_begin(slot, x, 25, 151, 26, C_BG);
  ui_box(x, 25, 151, 91, 6U, C_ROW);
  ui_box((int16_t)(x + 8), 33, 4, 13, 2U, color);
  (void)ui_text(F_BOLD, (int16_t)(x + 18), 45, LEFT, title, color);
  ui_end();
  ui_begin((uint8_t)(slot + 1U), x, 111, 151, 5, C_BG);
  ui_box(x, 25, 151, 91, 6U, C_ROW);
  ui_end();
}

static void details(const app_t *app)
{
  char buf[24];
  uint8_t i;
  uint8_t cells = app->s.chip.cells;
  const char *tile[4];
  bool on = app->state != STATE_ASLEEP;

  header(T("Details", "Детально"), C_TEAL, 1U, protocol(app));
  card(1U, 6, "USB-C", C_YELLOW);
  card(3U, 163, T("Battery", "Акумулятор"), C_GREEN);

#define VALUE(v, dec, unit) do { if (on) (void)put_str(put_num(buf, (v), 1U, (dec)), (unit)); else (void)put_str(buf, "--"); } while (0)
  VALUE((app->m.vbus_mv + 5UL) / 10UL, 2U, T(" V", " В"));
  card_row(5U, 6, 0U, T("Voltage", "Напруга"), buf);
  VALUE((app->m.ibus_ma + 5UL) / 10UL, 2U, T(" A", " А"));
  card_row(6U, 6, 1U, T("Current", "Струм"), buf);
  VALUE(((uint32_t)app->m.vbus_mv * app->m.ibus_ma / 1000UL + 50UL) / 100UL, 1U, T(" W", " Вт"));
  card_row(7U, 6, 2U, T("Power", "Потужність"), buf);
  VALUE((app->m.vbat_mv + 5UL) / 10UL, 2U, T(" V", " В"));
  card_row(8U, 163, 0U, T("Voltage", "Напруга"), buf);
  VALUE((app->m.ibat_ma + 5UL) / 10UL, 2U, T(" A", " А"));
  card_row(9U, 163, 1U, T("Current", "Струм"), buf);
  VALUE((uint32_t)app->m.vbat_mv / cells, 3U, T(" V", " В"));
  card_row(10U, 163, 2U, T("Per cell", "На банку"), buf);
#undef VALUE

  tile[0] = T("Board", "Плата"); /*S*/
  tile[1] = T("Battery", "АКБ"); /*S*/
  tile[2] = app->session_dir < 0 ? T("Used", "Віддано") : T("Charged", "Залито"); /*S*/
  tile[3] = T("Time", "Час"); /*S*/
  for (i = 0U; i < 4U; ++i) {
    int16_t x = (int16_t)(6 + 78 * i);
    if (i == 0U) put_temp(buf, app->m.ntc_temp_c10, true);
    else if (i == 1U) put_temp(buf, app->m.chip_temp_c10, on && app->m.chip_temp_ok);
    else if (i == 2U) (void)put_amp_hours(buf, app->session_mah);
    else (void)put_time(buf, app->session_ms / 60000UL);
    ui_begin((uint8_t)(11U + i), x, 122, 74, 45, C_BG);
    ui_box(x, 122, 74, 45, 6U, C_ROW);
    (void)ui_text(F_SMALL, (int16_t)(x + 37), 138, CENTER, tile[i], C_GRAY);
    (void)ui_text(F_BOLD, (int16_t)(x + 37), 158, CENTER, buf, C_LIGHT);
    ui_end();
  }
}

/* ---- graph ---- */

static void graph(const app_t *app)
{
  char now[16];
  char max[16];
  char scale[3][8];
  uint8_t top = 0U;
  uint8_t full;
  uint16_t i;
  int16_t x;

  for (i = 0U; i < GRAPH_POINTS; ++i) if (app->graph[i] > top) top = app->graph[i];
  full = top <= 50U ? 50U : (top <= 100U ? 100U : (top <= 150U ? 150U : 250U));

  header(T("Power", "Потужність"), C_ORANGE, 2U, protocol(app));

  (void)put_str(put_num(now, (app->power_mw + 50UL) / 100UL, 1U, 1U), T(" W", " Вт"));
  (void)put_str(put_num(max, top, 1U, 0U), T(" W", " Вт"));
  ui_begin(1U, 0, 25, 320, 19, C_BG);
  x = ui_text(F_BOLD, 34, 39, LEFT, T("Now ", "Зараз "), C_GRAY);
  (void)ui_text(F_BOLD, x, 39, LEFT, now, C_TEXT);
  (void)ui_text(F_BOLD, 312, 39, RIGHT, max, C_TEXT);
  (void)ui_text(F_BOLD, (int16_t)(312 - ui_width(F_BOLD, max)), 39, RIGHT, T("Max ", "Макс. "), C_GRAY);
  ui_end();

  ui_begin(2U, 0, 44, 320, 110, C_BG);
  for (i = 0U; i < 3U; ++i) {
    int16_t y = (int16_t)(48 + 51 * i);
    (void)put_num(scale[i], (uint32_t)full * (2U - i) / 2U, 1U, 0U);
    ui_box(34, y, 278, 1, 0U, C_TRACK);
    (void)ui_text(F_SMALL, 29, (int16_t)(y + 4), RIGHT, scale[i], C_GRAY);
  }
  ui_graph(34, 48, 278, 103, app->graph, app->graph_head, full, app->graph_stamp);
  ui_end();

  ui_begin(3U, 0, 154, 320, 18, C_BG);
  (void)ui_text(F_SMALL, 34, 166, LEFT, T("−30 min", "−30 хв"), C_GRAY); /*S*/
  (void)ui_text(F_SMALL, 173, 166, CENTER, T("−15 min", "−15 хв"), C_GRAY); /*S*/
  (void)ui_text(F_SMALL, 312, 166, RIGHT, T("now", "зараз"), C_GRAY); /*S*/
  ui_end();
}

/* ---- menu ---- */

static const char *menu_label(uint8_t item)
{
  switch (item) {
    case MENU_LANGUAGE: return T("Language", "Мова");
    case MENU_CELLS: return T("Cells", "Банок послідовно");
    case MENU_VOLTAGE: return T("Full voltage", "Напруга заряду");
    case MENU_CURRENT: return T("Charge current", "Струм заряду");
    case MENU_POWER: return T("Power limit", "Обмеження потужності");
    case MENU_TRICKLE: return T("Trickle current", "Струм передзаряду");
    case MENU_STOP: return T("Stop current", "Струм завершення");
    case MENU_RECHARGE: return T("Recharge below", "Дозаряд, якщо нижче");
    case MENU_LOW_BATTERY: return T("Discharge down to", "Розряджати до");
    case MENU_OUTPUT: return T("USB-C output", "Вихід USB-C");
    case MENU_TYPEC: return T("USB-C mode", "Режим USB-C");
    case MENU_NTC: return T("Battery heat guard", "Захист за темп. АКБ");
    case MENU_CAPACITY: return T("Capacity", "Ємність");
    case MENU_PERCENT: return T("Percent from", "Відсоток за");
    case MENU_BRIGHTNESS: return T("Brightness", "Яскравість");
    case MENU_SCREEN_OFF: return T("Screen off", "Вимкнути екран");
    case MENU_FAN_ON: return T("Fan starts at", "Вентилятор від");
    case MENU_FAN_OFF: return T("Fan stops at", "Вентилятор до");
    case MENU_TEMP_OFFSET: return T("Board temp. offset", "Поправка темп. плати");
    case MENU_ROTATION: return T("Rotation", "Поворот екрана");
    case MENU_WIFI: return "Wi-Fi";
    case MENU_RESET: return T("Reset settings", "Скинути налаштування");
    default: return T("About", "Про прошивку");
  }
}

static void menu_value(const app_t *app, uint8_t item, int16_t v, char *p)
{
  static const uint8_t watts[] = {30U, 45U, 60U, 65U, 100U, 140U};
  static const uint8_t recharge[] = {50U, 100U, 200U};
  const char *volts = T(" V", " В");

  switch (item) {
    case MENU_LANGUAGE: (void)put_str(p, v ? "Українська" : "English"); break;
    case MENU_CELLS: (void)put_str(put_num(p, (uint32_t)v, 1U, 0U), "S"); break;
    case MENU_VOLTAGE: (void)put_str(put_num(p, 250U + (uint32_t)v, 1U, 2U), volts); break;
    case MENU_CURRENT: (void)put_str(put_num(p, (uint32_t)v, 1U, 1U), T(" A", " А")); break;
    case MENU_POWER: (void)put_str(put_num(p, watts[v], 1U, 0U), T(" W", " Вт")); break;
    case MENU_TRICKLE:
    case MENU_STOP: (void)put_str(put_num(p, (uint32_t)v * 50U, 1U, 0U), T(" mA", " мА")); break;
    case MENU_RECHARGE: (void)put_str(put_num(p, 250U + app->s.chip.vset - recharge[v] / 10U, 1U, 2U), volts); break;
    case MENU_LOW_BATTERY: (void)put_str(put_num(p, 250U + (uint32_t)v * 10U, 1U, 2U), volts); break;
    case MENU_WIFI:
      if (v == 0) {
        (void)put_str(p, T("Auto", "Авто"));
        break;
      }
      v = v == 1;
      /* fall through */
    case MENU_OUTPUT:
    case MENU_NTC: (void)put_str(p, v ? T("On", "Увімк.") : T("Off", "Вимк.")); break;
    case MENU_TYPEC: (void)put_str(p, v == 0 ? T("In only", "Лише вхід") : (v == 1 ? T("Out only", "Лише вихід") : T("In and out", "Вхід і вихід"))); break;
    case MENU_CAPACITY: (void)put_str(put_num(p, (uint32_t)v, 1U, 1U), T(" Ah", " А·г")); break;
    case MENU_PERCENT: (void)put_str(p, v ? T("Voltage", "напругою") : T("Counter", "лічильником")); break;
    case MENU_BRIGHTNESS: (void)put_str(put_num(p, (uint32_t)v * 20U, 1U, 0U), "%"); break;
    case MENU_SCREEN_OFF:
      if (v == 0) (void)put_str(p, T("Never", "Ніколи"));
      else if (k_screen_off_s[v] < 60U) (void)put_str(put_num(p, k_screen_off_s[v], 1U, 0U), T(" s", " с"));
      else (void)put_str(put_num(p, k_screen_off_s[v] / 60U, 1U, 0U), T(" min", " хв"));
      break;
    case MENU_FAN_ON:
    case MENU_FAN_OFF: (void)put_str(put_num(p, (uint32_t)v, 1U, 0U), " °C"); break;
    case MENU_TEMP_OFFSET:
      p = put_str(p, v < 0 ? "-" : (v > 0 ? "+" : ""));
      (void)put_str(put_num(p, (uint32_t)(v < 0 ? -v : v), 1U, 1U), " °C");
      break;
    case MENU_ROTATION: (void)put_str(put_num(p, v ? 180U : 0U, 1U, 0U), "°"); break;
    default: *p = '\0'; break;
  }
}

static void title(const char *text, const char *right)
{
  ui_begin(0U, 0, 0, 320, 22, C_BG);
  (void)ui_text(F_BOLD, 8, 16, LEFT, text, C_TEAL);
  (void)ui_text(F_TXT, 312, 16, RIGHT, right, C_GRAY);
  ui_end();
}

static void menu(const app_t *app)
{
  char value[32];
  char buf[44];
  uint8_t i;

  (void)put_num(put_str(put_num(buf, app->menu_index + 1U, 1U, 0U), " / "), MENU_COUNT, 1U, 0U);
  title(T("Settings", "Налаштування"), buf);
  for (i = 0U; i < 5U; ++i) {
    uint8_t item = (uint8_t)(app->menu_top + i);
    int16_t y = (int16_t)(25 + 29 * i);
    bool on = item == app->menu_index;
    bool edit = on && app->editing;
    bool bad = on && app->write_failed;
    font_id_t font = on ? F_BOLD : F_TXT;

    if (bad) (void)put_str(value, T("Not written", "Не записано"));
    else menu_value(app, item, edit ? app->edit_value : menu_get(&app->s, item), value);
    if (edit) (void)put_str(put_str(put_str(buf, "–  "), value), "  +");
    else (void)put_str(buf, value);
    ui_begin((uint8_t)(1U + i), 6, y, 308, 26, C_BG);
    ui_box(6, y, 308, 26, 6U, on ? C_TEAL_BG : C_ROW);
    (void)ui_text(font, 16, (int16_t)(y + 18), LEFT, menu_label(item), on ? C_TEXT : C_LIGHT);
    (void)ui_text(font, 304, (int16_t)(y + 18), RIGHT, buf, bad ? C_RED : (on ? C_TEAL : C_GRAY));
    ui_end();
  }
}

/* ---- history ---- */

static const char *fault_name(uint8_t bits)
{
  if (bits & FAULT_SETTINGS) return T("Settings not written", "Налаштування не записано"); /*H*/
  if (bits & FAULT_SHORT) return T("Output short circuit", "Коротке замикання"); /*H*/
  if (bits & FAULT_OVERLOAD) return T("Output overload", "Перевантаження виходу"); /*H*/
  if (bits & FAULT_INPUT_OV) return T("Input voltage too high", "Зависока напруга входу"); /*H*/
  return T("Charging took too long", "Заряд триває задовго"); /*H*/
}

/* "25.12 22:10" */
static void put_date(char *p, uint32_t time)
{
  uint32_t days = time / 86400UL;
  uint32_t minutes = time % 86400UL / 60UL;
  uint32_t era;
  uint32_t year;
  uint32_t month;

  if (time == 0U) {
    (void)put_str(p, "--.--");
    return;
  }
  days += 719468UL;                             /* from 1 March of the year 0 */
  era = days % 146097UL;
  year = (era - era / 1460UL + era / 36524UL - era / 146096UL) / 365UL;
  days = era - (365UL * year + year / 4UL - year / 100UL);
  month = (5UL * days + 2UL) / 153UL;
  days = days - (153UL * month + 2UL) / 5UL + 1UL;
  p = put_str(put_num(p, days, 2U, 0U), ".");
  p = put_str(put_num(p, month < 10U ? month + 3U : month - 9U, 2U, 0U), " ");
  p = put_str(put_num(p, minutes / 60UL, 1U, 0U), ":");
  (void)put_num(p, minutes % 60UL, 2U, 0U);
}

static const char *record_name(const log_t *r, uint16_t *color)
{
  *color = r->type == LOG_CHARGE ? C_TEAL : (r->type == LOG_DISCHARGE ? C_ORANGE : C_RED);
  if (r->type == LOG_FAULT) return fault_name(r->why);
  return r->type == LOG_CHARGE ? T("Charge", "Заряд") : T("Discharge", "Розряд");
}

static void record_row(uint8_t slot, int16_t y, uint32_t back, bool selected)
{
  char date[16];
  char value[16];
  const char *name = "";
  uint16_t color = C_GRAY;
  log_t r;

  date[0] = value[0] = '\0';
  if (back < store_log_count()) {
    if (store_log_read(back, &r)) {
      put_date(date, r.time);
      name = record_name(&r, &color);
      if (r.type != LOG_FAULT) (void)put_amp_hours(value, r.mah);
    } else {
      (void)put_str(date, "--");
    }
  }
  ui_begin(slot, 6, y, 308, 26, C_BG);
  if (date[0] != '\0') ui_box(6, y, 308, 26, 6U, selected ? C_TEAL_BG : C_ROW);
  (void)ui_text(F_TXT, 16, (int16_t)(y + 18), LEFT, date, C_LIGHT);
  (void)ui_text(F_BOLD, 108, (int16_t)(y + 18), LEFT, name, color);
  (void)ui_text(F_BOLD, 304, (int16_t)(y + 18), RIGHT, value, C_TEXT);
  ui_end();
}

static void tile(uint8_t slot, int16_t x, int16_t w, const char *label, const char *value)
{
  ui_begin(slot, x, 25, w, 45, C_BG);
  ui_box(x, 25, w, 45, 6U, C_ROW);
  (void)ui_text(F_TXT, (int16_t)(x + w / 2), 41, CENTER, label, C_GRAY);
  (void)ui_text(F_BOLD, (int16_t)(x + w / 2), 61, CENTER, value, C_LIGHT);
  ui_end();
}

static void history(const app_t *app)
{
  char buf[16];
  const char *note = "";
  health_t h;
  uint8_t i;

  header(T("History", "Історія"), C_TEAL, 3U, protocol(app));
  journal_health(app, &h);
  (void)put_num(buf, h.cycles10, 1U, 1U);
  tile(1U, 6, 98, T("Cycles", "Цикли"), buf);
  if (h.measured_mah != 0U) (void)put_amp_hours(buf, h.measured_mah);
  else (void)put_str(buf, "--");
  tile(2U, 111, 98, T("Real capacity", "Ємність"), buf);
  if (h.measured_mah != 0U) (void)put_str(put_num(buf, (h.measured_mah * 100UL + app->s.capacity_mah / 2UL) / app->s.capacity_mah, 1U, 0U), "%");
  tile(3U, 216, 98, T("Of nominal", "Від номіналу"), buf);

  if (!app->flash_ok || store_state() == STORE_NONE) note = T("No memory chip", "Немає мікросхеми пам'яті");
  else if (store_state() == STORE_ERASING) note = T("Preparing the memory, up to 3 min", "Готую пам'ять, до 3 хвилин");
  else if (store_log_count() == 0U) note = T("Nothing recorded yet", "Записів ще немає");
  for (i = 0U; i < 3U; ++i) {
    if (i == 1U && note[0] != '\0') {
      ui_begin(5U, 6, 108, 308, 26, C_BG);
      (void)ui_text(F_TXT, 160, 126, CENTER, note, C_GRAY);
      ui_end();
    } else {
      record_row((uint8_t)(4U + i), (int16_t)(79 + 29 * i), i, false);
    }
  }
}

static void log_list(const app_t *app)
{
  char buf[24];
  uint8_t i;

  (void)put_num(put_str(put_num(buf, app->log_index + 1U, 1U, 0U), " / "), store_log_count(), 1U, 0U);
  title(T("History", "Історія"), buf);
  for (i = 0U; i < 5U; ++i) record_row((uint8_t)(1U + i), (int16_t)(25 + 29 * i), (uint32_t)app->log_top + i, app->log_top + i == app->log_index);
}

static void put_unit(char *p, uint32_t v, uint8_t dec, const char *unit)
{
  (void)put_str(put_num(p, v, 1U, dec), unit);
}

static void record(const app_t *app)
{
  const log_t *r = &app->record;
  bool fault_rec = r->type == LOG_FAULT;
  uint32_t ma = (uint32_t)(r->ibat_ma < 0 ? -r->ibat_ma : r->ibat_ma);
  const char *label[4];
  char value[4][16];
  char date[16];
  char scale[2][8];
  char line[64];
  char *p;
  uint16_t color;
  uint16_t i;
  uint8_t top = 0U;
  uint8_t full;

  put_date(date, r->time);
  ui_begin(0U, 0, 0, 320, 22, C_BG);
  (void)record_name(r, &color);
  (void)ui_text(F_BOLD, 8, 16, LEFT, record_name(r, &color), color);
  (void)ui_text(F_TXT, 312, 16, RIGHT, date, C_GRAY);
  ui_end();

  if (fault_rec) {
    label[0] = T("Battery", "АКБ");
    label[1] = T("Current", "Струм");
    label[2] = "USB-C";
    label[3] = T("Board", "Плата");
    put_unit(value[0], (r->vbat_mv + 5UL) / 10UL, 2U, T(" V", " В"));
    put_unit(value[1], (ma + 5UL) / 10UL, 2U, T(" A", " А"));
    put_unit(value[2], (r->vbus_mv + 5UL) / 10UL, 2U, T(" V", " В"));
    put_temp(value[3], (int16_t)(r->t_board * 10), true);
  } else {
    label[0] = T("Time", "Час");
    label[1] = T("Level, %", "Рівень, %");
    label[2] = r->type == LOG_CHARGE ? T("Charged", "Залито") : T("Used", "Віддано");
    label[3] = T("Energy", "Енергія");
    (void)put_time(value[0], r->seconds / 60UL);
    p = put_str(put_num(value[1], r->percent_from, 1U, 0U), "–");
    (void)put_num(p, r->percent_to, 1U, 0U);
    (void)put_amp_hours(value[2], r->mah);
    if (r->mwh < 1000000UL) put_unit(value[3], (r->mwh + 50UL) / 100UL, 1U, T(" Wh", " Вт·г"));
    else put_unit(value[3], (r->mwh + 500UL) / 1000UL, 0U, T(" Wh", " Вт·г"));
  }
  for (i = 0U; i < 4U; ++i) tile((uint8_t)(1U + i), (int16_t)(6 + 78 * i), 74, label[i], value[i]);

  for (i = 0U; i < GRAPH_POINTS; ++i) if (app->curve[i] > top) top = app->curve[i];
  full = top <= 20U ? 20U : (top <= 50U ? 50U : (top <= 100U ? 100U : (top <= 150U ? 150U : 250U)));
  if (fault_rec) {
    p = put_str(line, T("Power before it, ", "Потужність перед цим, "));
    (void)put_time(p, (r->trace_count * 2UL + 30UL) / 60UL);
  } else {
    p = put_str(line, r->why == END_FULL ? T("Full", "Заряджено") : (r->why == END_EMPTY ? T("Empty", "Розряджено") :
                (r->why == END_FAULT ? T("Fault", "Несправність") : T("Unplugged", "Від'єднано"))));
    p = put_str(p, T(", up to ", ", до "));
    p = put_str(put_num(p, (r->max_w10 + 5UL) / 10UL, 1U, 0U), T(" W", " Вт"));
    p = put_str(p, ", ");
    put_temp(p, (int16_t)(r->t_board * 10), true);
  }
  ui_begin(5U, 6, 73, 308, 19, C_BG);
  (void)ui_text(F_TXT, 160, 87, CENTER, line, C_LIGHT);
  ui_end();
  ui_begin(6U, 0, 93, 320, 79, C_BG);
  for (i = 0U; i < 2U; ++i) {
    int16_t y = (int16_t)(99 + 66 * i);
    (void)put_num(scale[i], i == 0U ? full : 0U, 1U, 0U);
    ui_box(34, y, 278, 1, 0U, C_TRACK);
    (void)ui_text(F_SMALL, 29, (int16_t)(y + 4), RIGHT, scale[i], C_GRAY);
  }
  ui_graph(34, 99, 278, 67, app->curve, 0U, full, r->seq);
  ui_end();
}

/* ---- about, reset ---- */

static void info_row(uint8_t i, const char *label, const char *value, uint16_t color)
{
  int16_t y = (int16_t)(25 + 29 * i);

  ui_begin((uint8_t)(1U + i), 6, y, 308, 26, C_BG);
  ui_box(6, y, 308, 26, 6U, C_ROW);
  (void)ui_text(F_TXT, 16, (int16_t)(y + 18), LEFT, label, C_LIGHT);
  (void)ui_text(F_TXT, 304, (int16_t)(y + 18), RIGHT, value, color);
  ui_end();
}

static const char *error_code(ip2366_err_t err)
{
  switch (err) {
    case IP2366_ERR_LOAD: return "ERR:LOAD";
    case IP2366_ERR_CELLS: return "ERR:CELLS";
    case IP2366_ERR_VOLT: return "ERR:VOLT";
    case IP2366_ERR_CURR: return "ERR:CURR";
    default: return "OK";
  }
}

static void about(const app_t *app)
{
  static const char hex[] = "0123456789ABCDEF";
  char buf[24];
  char *p;
  uint8_t rev = ip2366_revision();
  uint8_t i;

  title(T("About", "Про прошивку"), "");
  info_row(0U, T("Firmware", "Прошивка"), FW_VERSION, C_GRAY); /* 0123456789.-dev */
  p = put_str(buf, "IP2366 ");
  if (rev == 0U) (void)put_str(p, "--");
  else if (rev == 0xFFU) (void)put_str(p, T("old", "старий"));
  else if (rev <= 3U) { *p++ = (char)('A' + rev); *p = '\0'; }
  else (void)put_num(p, rev, 1U, 0U);
  info_row(1U, T("Power chip", "Силовий чип"), buf, C_GRAY);
  info_row(2U, T("Chip settings", "Налаштування чипа"), rev == 0U ? "--" : error_code(app->chip_err),
           rev == 0U ? C_GRAY : (app->chip_err == IP2366_OK ? C_GREEN : C_RED));
  p = buf;
  for (i = 0U; i < 3U; ++i) {
    *p++ = hex[app->flash_id[i] >> 4];
    *p++ = hex[app->flash_id[i] & 15U];
    *p++ = i == 2U ? '\0' : ' ';
  }
  info_row(3U, T("Extra memory", "Додаткова пам'ять"), app->flash_ok ? buf : T("none", "немає"), C_GRAY);
}

static void button(uint8_t slot, int16_t y, const char *text, uint16_t bg)
{
  int16_t w = (int16_t)(ui_width(F_BOLD, text) + 28);

  ui_begin(slot, 40, y, 240, 28, bg);
  ui_box((int16_t)(160 - w / 2), y, w, 28, 7U, C_RED);
  (void)ui_text(F_BOLD, 160, (int16_t)(y + 19), CENTER, text, C_TEXT);
  ui_end();
}

static void reset_screen(void)
{
  title(T("Reset settings", "Скинути налаштування"), "");
  ui_begin(1U, 0, 40, 320, 60, C_BG);
  (void)ui_text(F_HEAD, 160, 60, CENTER, T("Reset everything?", "Скинути все?"), C_TEXT); /*H*/
  (void)ui_text(F_TXT, 160, 86, CENTER, T("It will be 4S, 3.65 V, English", "Буде 4S, 3.65 В, англійська"), C_GRAY);
  ui_end();
  button(2U, 116, T("Hold S2: reset", "Тримай S2: скинути"), C_BG);
}

/* ---- fault ---- */

static void fault(const app_t *app)
{
  const char *head = fault_name(app->faults);
  const char *line;
  char buf[64];

  if (app->faults & FAULT_SETTINGS) {
    line = ip2366_charge_blocked() ? T("Charging is off. ", "Заряд вимкнено. ") : T("Unplug the charger! ", "Від'єднай зарядне! ");
    (void)put_str(put_str(buf, line), error_code(app->chip_err));
    line = buf;
  } else if (app->faults & FAULT_SHORT) {
    line = T("Output is off. Remove the load.", "Вихід вимкнено. Від'єднай споживача.");
  } else if (app->faults & FAULT_OVERLOAD) {
    line = T("Remove the load.", "Від'єднай споживача.");
  } else if (app->faults & FAULT_INPUT_OV) {
    line = T("Unplug the charger.", "Від'єднай зарядне.");
  } else {
    line = T("The chip stopped it. Check the battery.", "Чип зупинив його. Перевір акумулятор.");
  }
  ui_begin(1U, 0, 10, 320, 90, C_RED_BG);
  ui_icon('!', 148, 16, C_RED);
  (void)ui_text(F_HEAD, 160, 66, CENTER, head, C_TEXT);
  (void)ui_text(F_TXT, 160, 92, CENTER, line, C_LIGHT);
  ui_end();
  button(2U, 116, T("S2: reset", "S2: скинути"), C_RED_BG);
}

void screens_reset(void)
{
  g_screen = 0xFFU;
}

void screens_draw(const app_t *app)
{
  if (g_screen != (uint8_t)app->screen || g_lang != app->s.language) {
    g_screen = (uint8_t)app->screen;
    g_lang = app->s.language;
    ui_clear(app->screen == SCREEN_FAULT ? C_RED_BG : C_BG);
  }
  g_uk = app->s.language != 0U;
  g_wifi = app->wifi;
  g_fan = app->fan;
  switch (app->screen) {
    case SCREEN_HOME: home(app); break;
    case SCREEN_DETAILS: details(app); break;
    case SCREEN_GRAPH: graph(app); break;
    case SCREEN_HISTORY: history(app); break;
    case SCREEN_MENU: menu(app); break;
    case SCREEN_LOG: log_list(app); break;
    case SCREEN_RECORD: record(app); break;
    case SCREEN_ABOUT: about(app); break;
    case SCREEN_RESET: reset_screen(); break;
    default: fault(app); break;
  }
}