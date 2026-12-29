#include "app.h"
#include "board.h"
#include "journal.h"
#include "link.h"
#include "project_config.h"
#include "st7735.h"
#include "thermistor.h"
#include <stddef.h>
#include <string.h>

#define SAMPLE_MS          400U
#define SAMPLE_DARK_MS     1000U     /* screen off, chip awake; or somebody is pressing buttons */
#define KEYS_BUSY_MS       300U
#define SAMPLE_ASLEEP_MS   30000U    /* screen off, chip asleep: do not keep it awake */
#define RETRY_MS           3000U     /* settings were refused, try again */
#define LOST_SAMPLES       3U
#define GRAPH_STEP_MS      (1800000UL / GRAPH_POINTS)
#define SAVE_BUSY_MS       300000UL  /* the charge counter wears the flash page */
#define SAVE_IDLE_MS       60000UL
#define FAN_MIN_MS         10000UL
#define FAN_PICTURE_MS     100U
#define NTC_BURST          9U        /* conversions in a row, 0.4 ms */
#define NTC_KEPT           5U        /* samples */
#define OUTPUT_MIN_MV      2000U     /* less on USB-C: the output is off */
#define OUTPUT_SAMPLES     4U        /* it needs a moment to start */
#define INPUT_MIN_MV       4000U     /* on USB-C without an output: a charger */
#define INPUT_SAMPLES      3U        /* the voltage of a switched off output needs a moment to fall */
#define WAKE_PULSE_MS      500U      /* the chip takes 0.1..2 s as a short press */
#define WAKE_PAUSE_MS      2000U     /* two presses within 1 s switch it off */
#define WAKE_READY_MS      150U      /* no I2C before that */
#define MENU_HOME_MS       10000UL   /* no key in the settings: back to home */
#define LOG_HOME_MS        60000UL   /* reading the history takes longer */
#define MEMORY_AGAIN_MS    10000U    /* no answer: absent, or busy with its first erase */
#define LOG_ROWS           5U
#define LINK_STATE_MS      1000U
#define LINK_SETTINGS_MS   10000U    /* and at once after a change */
#define LINK_LOST_MS       12000U    /* the ESP reports every 5 s */
#define WIFI_HOLD_MS       120000UL  /* nothing connected any more: time to report it */
#define WIFI_KEY_MS        600000UL  /* after a double press of S2 and after a start: settings, updates */
#define DOUBLE_MS          500U      /* between two presses of S2 */
#define REST_CELL_MV       3300U     /* LiFePO4 at rest: about 70 % */
#define REST_MAX_MS        86400000UL /* the board itself takes about 1 Ah a day */
#define REST_END_SAMPLES   3U
#define MAMS_PER_CMAH      36000L

const uint16_t k_screen_off_s[SCREEN_OFF_STEPS] = {0U, 5U, 10U, 30U, 60U, 300U};

#ifndef SIM
static
#endif
app_t g_app;

static struct {
  uint32_t sample_ms;
  uint32_t activity_ms;
  uint32_t save_ms;
  uint32_t retry_ms;
  uint32_t fan_ms;
  uint32_t fan_picture_ms;
  uint32_t graph_ms;
  uint32_t graph_sum;       /* W * ms */
  uint32_t repeat_ms;
  uint32_t capacity_cmah;
  uint32_t remaining_cmah;
  int32_t cycle_cmah;       /* since full or empty, minus: discharged */
  uint32_t memory_ms;
  uint32_t session_mams;    /* rest below 1 mAh */
  uint32_t session_mws;     /* rest below 1 mWh */
  uint32_t wake_ms;
  uint32_t link_state_ms;
  uint32_t link_settings_ms;
  uint32_t link_heard_ms;
  uint32_t wifi_ms;
  uint32_t click_ms;
  uint32_t rest_ms;
  uint32_t wifi_hold;       /* the ESP stays on that long after wifi_ms */
  int32_t rest_mams;
  int32_t avg_ma;
  uint8_t repeat_key;
  uint8_t repeats;          /* steps made by holding the button */
  uint8_t lost;
  uint8_t port;             /* 0 nothing, 1 charger, 2 device */
  uint8_t no_vbus;          /* samples in a row with a device but no voltage */
  uint8_t vbus_in;          /* samples in a row with a voltage that is not ours */
  uint8_t low;              /* samples in a row at the lower limit */
  uint8_t rest_end;         /* samples in a row that ask for charging again */
  uint8_t faults_seen;
  uint8_t faults_hidden;
  int8_t dir;
  bool plugged;
  bool fan_on;
  bool was_full;
  bool near_empty;          /* the last sample: a load and the voltage at the lower limit */
  bool dark;
  bool showing;             /* the panel is awake, light it after the next picture */
  bool swallow_key;
  bool waking;
  bool wake_used;
  bool dirty;
  bool apply_again;         /* a setting was changed while the chip was asleep */
  bool resting;             /* full: the chip must not recharge */
  bool rested;              /* this full battery had its rest */
  bool link_settings_due;
  bool wifi_on;
  bool wifi_used;           /* a charger or a device is connected */
  bool wifi_muted;          /* switched off with S2: until something is connected again */
  bool click;               /* S2 was pressed once, maybe again */
} g;

/* ---- menu data ---- */

typedef struct {
  uint8_t offset;
  uint8_t min;
  uint8_t max;
} menu_def_t;

#define AT(field) (uint8_t)offsetof(app_settings_t, field)

static const menu_def_t k_menu[MENU_COUNT] = {
  [MENU_LANGUAGE] = {AT(language), 0U, 1U},
  [MENU_CELLS] = {AT(chip.cells), 2U, 6U},
  [MENU_VOLTAGE] = {AT(chip.vset), 100U, 190U},
  [MENU_CURRENT] = {AT(chip.iset), 10U, 97U},
  [MENU_POWER] = {AT(chip.power), 0U, 5U},
  [MENU_TRICKLE] = {AT(chip.trickle), 2U, 20U},
  [MENU_STOP] = {AT(chip.stop), 1U, 15U},
  [MENU_RECHARGE] = {AT(chip.recharge), 0U, 2U},
  [MENU_LOW_BATTERY] = {AT(chip.low_bat), 0U, 7U},
  [MENU_OUTPUT] = {AT(chip.output_en), 0U, 1U},
  [MENU_TYPEC] = {AT(chip.typec), 0U, 2U},
  [MENU_NTC] = {AT(chip.ntc_en), 0U, 1U},
  [MENU_CAPACITY] = {0U, 0U, 0U},
  [MENU_PERCENT] = {AT(percent_by_voltage), 0U, 1U},
  [MENU_BRIGHTNESS] = {AT(brightness), 1U, 5U},
  [MENU_SCREEN_OFF] = {AT(screen_off), 0U, SCREEN_OFF_STEPS - 1U},
  [MENU_FAN_ON] = {AT(fan_on_temp_c), 0U, 100U},
  [MENU_FAN_OFF] = {AT(fan_off_temp_c), 0U, 100U},
  [MENU_TEMP_OFFSET] = {0U, 0U, 0U},
  [MENU_ROTATION] = {AT(rotated), 0U, 1U},
  [MENU_WIFI] = {AT(wifi), 0U, 2U},
};

static bool menu_is_value(uint8_t item) { return item < MENU_RESET; }
static bool menu_is_chip(uint8_t item) { return item >= MENU_CELLS && item <= MENU_NTC; }

int16_t menu_get(const app_settings_t *s, uint8_t item)
{
  if (!menu_is_value(item)) return 0;
  if (item == MENU_CAPACITY) return (int16_t)(s->capacity_mah / 100UL);
  if (item == MENU_TEMP_OFFSET) return s->temp_offset_c10;
  return ((const uint8_t *)s)[k_menu[item].offset];
}

void menu_set(app_settings_t *s, uint8_t item, int16_t value)
{
  if (!menu_is_value(item)) return;
  if (item == MENU_CAPACITY) s->capacity_mah = (uint32_t)value * 100UL;
  else if (item == MENU_TEMP_OFFSET) s->temp_offset_c10 = (int8_t)value;
  else ((uint8_t *)s)[k_menu[item].offset] = (uint8_t)value;
}

void menu_limits(uint8_t item, int16_t *min, int16_t *max)
{
  *min = item == MENU_TEMP_OFFSET ? -100 : (item == MENU_CAPACITY ? 10 : k_menu[item].min);
  *max = item == MENU_TEMP_OFFSET ? 100 : (item == MENU_CAPACITY ? 2500 : k_menu[item].max);
}

/* ---- battery percent ---- */

static bool input_active(const sw6236_metrics_t *m) { return (m->port_online & 0x04U) != 0U; }
static bool output_active(const sw6236_metrics_t *m) { return (m->port_online & 0x08U) != 0U; }
static bool battery_full(const sw6236_metrics_t *m) { return (m->mode_status & 0x10U) != 0U; }
static bool is_lifepo(void) { return g_app.s.chip.vset < 138U; }   /* below 3.88 V */

static uint8_t percent_from_voltage(void)
{
  static const uint8_t pct[] = {0U, 10U, 20U, 40U, 60U, 80U, 92U, 100U};
  static const uint16_t lifepo[] = {2800U, 3000U, 3150U, 3250U, 3300U, 3400U, 3550U, 3650U};
  static const uint16_t li_ion[] = {3200U, 3500U, 3650U, 3750U, 3850U, 3950U, 4050U, 4200U};
  const uint16_t *t = is_lifepo() ? lifepo : li_ion;
  uint32_t full = 2500UL + 10UL * g_app.s.chip.vset;
  uint32_t mv = g_app.m.vbat_mv / g_app.s.chip.cells;
  uint8_t i;

  if (mv >= full) return 100U;
  if (!is_lifepo()) mv = mv * 4200UL / full;
  if (mv <= t[0]) return 0U;
  for (i = 1U; i < 8U; ++i) {
    if (mv <= t[i]) return (uint8_t)(pct[i - 1U] + (mv - t[i - 1U]) * (uint32_t)(pct[i] - pct[i - 1U]) / (uint32_t)(t[i] - t[i - 1U]));
  }
  return 100U;
}

static void gauge_set(uint8_t percent)
{
  g.remaining_cmah = g.capacity_cmah * percent / 100UL;
  g.rest_mams = 0;
}

static void show_percent(void)
{
  uint32_t p;

  if (g_app.s.percent_by_voltage) {
    static uint16_t filtered;     /* 1/64 % */
    uint16_t now = (uint16_t)(percent_from_voltage() * 64U);

    if (filtered == 0U) filtered = now;
    else filtered = (uint16_t)(filtered + ((int16_t)(now - filtered)) / 4);
    p = (filtered + 32U) / 64U;
  } else {
    p = (g.remaining_cmah * 10UL / (g.capacity_cmah / 100UL) + 5UL) / 10UL;
  }
  g_app.percent = p > 100U ? 100U : (uint8_t)p;
}

static void gauge_init(void)
{
  g.capacity_cmah = g_app.s.gauge_capacity_mah * 100UL;
  g.remaining_cmah = g_app.s.gauge_remaining_mah * 100UL;
  if (!g_app.s.gauge_learned && g_app.s.gauge_remaining_mah == 0U) gauge_set(percent_from_voltage());
}

/* Full or empty reached. The capacity is learned from a whole run down only: a charge takes about 10 % more
   than the battery gives back. */
static void gauge_end(bool full)
{
  uint32_t run = (uint32_t)-g.cycle_cmah;      /* the wrong way round: huge */

  if (!full && g.was_full && run > g.capacity_cmah / 2UL && run <= 25000000UL) {
    g.capacity_cmah = run;
    g_app.s.gauge_learned = 1U;
    journal_measured((run + 50UL) / 100UL);
  }
  gauge_set(full ? 100U : 0U);
  g.cycle_cmah = 0;
  g.was_full = full;
}

static void gauge_update(uint32_t elapsed_ms)
{
  const sw6236_metrics_t *m = &g_app.m;
  uint32_t ma = m->ibat_ma;
  int32_t mams;
  int32_t step;
  int32_t left;
  int32_t top = (int32_t)(g.capacity_cmah / 100UL * 99UL);     /* 100 % only when the chip says full */
  uint32_t limit = g_app.s.chip.cells * (2500UL + 100UL * g_app.s.chip.low_bat);

  if (g.dir != 0 && ma < 30000UL) {
    if (elapsed_ms > 60000UL) elapsed_ms = 60000UL;     /* keeps the products inside 32 bits */
    mams = (int32_t)(ma * elapsed_ms);
    g_app.session_ms += elapsed_ms;
    g.session_mams += (uint32_t)mams;
    g_app.session_mah += g.session_mams / 3600000UL;
    g.session_mams %= 3600000UL;
    g.session_mws += (g_app.power_mw / 10UL) * elapsed_ms / 100UL;
    g_app.session_mwh += g.session_mws / 3600UL;
    g.session_mws %= 3600UL;

    g.rest_mams += g.dir > 0 ? mams : -mams;
    step = g.rest_mams / MAMS_PER_CMAH;
    g.rest_mams %= MAMS_PER_CMAH;
    left = (int32_t)g.remaining_cmah + step;
    if (left < 0) left = 0;
    if (step > 0 && left > top) left = (int32_t)g.remaining_cmah > top ? (int32_t)g.remaining_cmah : top;
    g.remaining_cmah = (uint32_t)left;
    g.cycle_cmah += step;

    if (g.avg_ma == 0) g.avg_ma = (int32_t)ma;
    else g.avg_ma += ((int32_t)ma - g.avg_ma) / 8;
  } else {
    g.avg_ma = 0;
  }

  if (g.dir < 0 && m->vbat_mv != 0U && m->vbat_mv <= limit) {
    if (g.low < 5U) g.low++;            /* a short dip under load is not an empty battery */
  } else {
    g.low = 0U;
  }
  if (g.near_empty && g.dir <= 0 && ma < 50U) g.low = 5U;     /* the chip was faster and switched the output off */
  g.near_empty = g.dir < 0 && ma >= 300U && m->vbat_mv != 0U && m->vbat_mv <= limit + g_app.s.chip.cells * 15UL;
  if (battery_full(m) && input_active(m)) gauge_end(true);
  else if (g.low >= 5U) gauge_end(false);

  g_app.minutes_left = 0xFFFFU;
  if (g.avg_ma >= 100) {
    uint32_t cmah = g.dir > 0 ? g.capacity_cmah - g.remaining_cmah : g.remaining_cmah;
    uint32_t minutes = cmah * 6UL / (uint32_t)g.avg_ma;      /* cmAh * 60 / (mA * 10) */
    minutes /= 10UL;
    if (minutes < 6000UL) g_app.minutes_left = (uint16_t)minutes;
  }
  show_percent();
}

/* ---- settings ---- */

static void save(void)
{
  g_app.s.gauge_capacity_mah = (g.capacity_cmah + 50UL) / 100UL;
  g_app.s.gauge_remaining_mah = (g.remaining_cmah + 50UL) / 100UL;
  if (g_app.s.gauge_remaining_mah > g_app.s.gauge_capacity_mah) g_app.s.gauge_remaining_mah = g_app.s.gauge_capacity_mah;
  g_app.s.last_page = (uint8_t)(g_app.page == SCREEN_HISTORY ? SCREEN_HOME : g_app.page);
  (void)app_settings_save(&g_app.s);
  g.save_ms = millis();
}

static void apply_display(void)
{
  st7735_set_brightness((uint8_t)(g_app.s.brightness * 20U));
  st7735_set_rotation(g_app.s.rotated ? 2U : 1U);
  screens_reset();
}

static void set_chip_error(ip2366_err_t err)
{
  if (err != IP2366_NO_ANSWER) g_app.chip_err = err;
}

/* From the menu or from Home Assistant. False when the chip did not take it. */
static bool store_value(uint8_t item, int16_t value)
{
  bool changed = menu_get(&g_app.s, item) != value;
  bool ok = true;

  if (changed) {
    menu_set(&g_app.s, item, value);
    if (item == MENU_CAPACITY) {
      uint8_t percent = g_app.percent;
      g.capacity_cmah = g_app.s.capacity_mah * 100UL;
      g_app.s.gauge_learned = 0U;
      g.cycle_cmah = 0;
      g.was_full = false;
      gauge_set(percent);
    }
    save();
    if (item == MENU_WIFI) {
      g.wifi_muted = false;
      if (value == 2) g.wifi_hold = 0U;
    }
    if (item == MENU_BRIGHTNESS || item == MENU_ROTATION) apply_display();
  }
  if (menu_is_chip(item)) {
    ip2366_err_t err = ip2366_apply(&g_app.s.chip);
    set_chip_error(err);
    g.apply_again = err == IP2366_NO_ANSWER;
    ok = err == IP2366_OK && ip2366_all_written();
    if (changed && (item == MENU_CELLS || item == MENU_VOLTAGE) && g_app.known) gauge_set(percent_from_voltage());
  }
  show_percent();
  g.link_settings_due = true;
  return ok;
}

static void factory_reset(void)
{
  app_settings_defaults(&g_app.s);
  g.capacity_cmah = g_app.s.capacity_mah * 100UL;
  g.cycle_cmah = 0;
  g.was_full = false;
  gauge_set(percent_from_voltage());
  g_app.page = SCREEN_HOME;
  save();
  set_chip_error(ip2366_apply(&g_app.s.chip));
  apply_display();
  show_percent();
  g.link_settings_due = true;
}

/* ---- measuring ---- */

/* The chip marks only a real USB-C charger. One with a USB-A socket (5 V, QC) charges without that mark. */
static void find_charger(sw6236_metrics_t *m)
{
  uint8_t phase = (uint8_t)(m->mode_status & 0x07U);

  if (output_active(m) || m->vbus_mv < INPUT_MIN_MV || ((phase == 0U || phase > 5U) && (m->mode_status & 0x08U))) g.vbus_in = 0U;
  else if (g.vbus_in < INPUT_SAMPLES) g.vbus_in++;
  if (g.vbus_in >= INPUT_SAMPLES) m->port_online |= 0x04U;
}

static uint16_t median(const uint16_t *v, uint8_t n)
{
  uint16_t s[NTC_BURST];
  uint8_t i;
  uint8_t k;

  for (i = 0U; i < n; ++i) {
    for (k = i; k > 0U && s[k - 1U] > v[i]; --k) s[k] = s[k - 1U];
    s[k] = v[i];
  }
  return s[n / 2U];
}

/* The wires of the thermistor pick up the switching of the coil: single readings are off by tens of degrees. */
static uint16_t read_ntc(void)
{
  static uint16_t kept[NTC_KEPT];
  static uint8_t used;
  static uint8_t at;
  uint16_t burst[NTC_BURST];
  uint8_t i;

  for (i = 0U; i < NTC_BURST; ++i) burst[i] = adc_read_pa0();
  kept[at] = median(burst, NTC_BURST);
  at = (uint8_t)((at + 1U) % NTC_KEPT);
  if (used < NTC_KEPT) used++;
  return median(kept, used);
}

static void run_fan(uint32_t now)
{
  int16_t t = (int16_t)(thermistor_temperature_c10(read_ntc()) + g_app.s.temp_offset_c10);
  int16_t on = (int16_t)(g_app.s.fan_on_temp_c * 10);
  int16_t off = (int16_t)(g_app.s.fan_off_temp_c * 10);
  bool run;

  g_app.m.ntc_temp_c10 = t;
  if (off > on) off = on;
  run = g.fan_on ? (now - g.fan_ms < FAN_MIN_MS || t > off) : t >= on;
  if (run && !g.fan_on) g.fan_ms = now;
  if (run != g.fan_on) {
    g.fan_on = run;
    fan_set(run);
  }
}

/* The icon in the header turns while the fan runs. */
static void turn_fan_icon(uint32_t now)
{
  bool seen = g_app.screen < SCREEN_MENU && g_app.faults == 0U;

  if (!g.fan_on) {
    if (g_app.fan == 0U) return;
    g_app.fan = 0U;
  } else {
    if (now - g.fan_picture_ms < FAN_PICTURE_MS) return;
    g.fan_picture_ms = now;
    g_app.fan = (uint8_t)(g_app.fan % FAN_PICTURES + 1U);
  }
  if (seen) g.dirty = true;
}

static void screen_on(uint32_t now)
{
  g.activity_ms = now;
  if (!g.dark) return;
  g.dark = false;
  g.showing = true;
  g.sample_ms = now - SAMPLE_DARK_MS;   /* fresh values first */
  st7735_wake();
  g.dirty = true;
}

static void find_faults(uint32_t now)
{
  const sw6236_metrics_t *m = &g_app.m;
  uint8_t bits = 0U;
  uint8_t shown = g_app.faults;

  if (m->online) {
    if (m->discharge_error & 0x04U) bits |= FAULT_SHORT;
    if (m->discharge_error & 0x08U) bits |= FAULT_OVERLOAD;
    if (m->system_status & 0x40U) bits |= FAULT_INPUT_OV;
    if ((m->mode_status & 0x07U) == 6U) bits |= FAULT_TIMEOUT;
  }
  if (g_app.chip_err != IP2366_OK) bits |= FAULT_SETTINGS;
  g.faults_hidden &= bits;
  g_app.faults = (uint8_t)(bits & (g.faults_seen | FAULT_SETTINGS) & (uint8_t)~g.faults_hidden);   /* twice in a row */
  g.faults_seen = bits;
  if (g_app.faults & (uint8_t)~shown) {
    screen_on(now);
    journal_fault(&g_app, now, g_app.faults);
  }
}

static void find_state(uint32_t now)
{
  const sw6236_metrics_t *m = &g_app.m;
  bool in = m->online && input_active(m);
  bool out = m->online && output_active(m) && !in;
  uint8_t phase = (uint8_t)(m->mode_status & 0x07U);
  uint8_t port = in ? 1U : (out ? 2U : 0U);
  int8_t dir = 0;

  if (!out || m->vbus_mv >= OUTPUT_MIN_MV) g.no_vbus = 0U;
  else if (g.no_vbus < OUTPUT_SAMPLES) g.no_vbus++;

  if (!m->online) g_app.state = STATE_ASLEEP;
  else if (g_app.chip_err != IP2366_OK) g_app.state = STATE_BLOCKED;
  else if (in && battery_full(m)) g_app.state = STATE_CHARGED;
  else if (in && phase >= 1U && phase <= 3U) g_app.state = STATE_CHARGING;
  else if (in) g_app.state = STATE_CONNECTED;
  else if (out && g.no_vbus == 0U) g_app.state = STATE_DISCHARGING;
  else if (g.no_vbus >= OUTPUT_SAMPLES) g_app.state = STATE_NO_OUTPUT;
  else g_app.state = STATE_STANDBY;

  if (g_app.state == STATE_CHARGING) dir = 1;
  if (g_app.state == STATE_DISCHARGING) dir = -1;
  if (dir != 0 && (dir != g_app.session_dir || !g.plugged)) {   /* a new charge or discharge */
    g_app.session_dir = dir;
    g_app.session_mah = 0U;
    g_app.session_ms = 0U;
    g_app.session_mwh = 0U;
    g.session_mams = 0U;
    g.session_mws = 0U;
    g.avg_ma = 0;
  }
  g.dir = dir;
  if (m->online) {
    if (port != 0U && port != g.port) screen_on(now);     /* a charger or a device was just connected */
    g.port = port;
    if (dir != 0 || !(in || out)) g.plugged = in || out;
  }
}

/* LiFePO4 falls below every recharge level of the chip within a minute after the charge, and the chip
   would start again and again. So a full battery rests until the charger is replugged, the voltage is
   really low or a day has passed. */
static void run_rest(uint32_t now)
{
  bool full = g_app.state == STATE_CHARGED;
  bool rest = g.resting;

  if (!rest) {
    if (!full) g.rested = false;
    else if (!g.rested && is_lifepo()) rest = true;
    g.rest_ms = now;
    g.rest_end = 0U;
  } else if (full && is_lifepo() && g_app.m.vbat_mv >= (uint32_t)g_app.s.chip.cells * REST_CELL_MV && now - g.rest_ms < REST_MAX_MS) {
    g.rest_end = 0U;
  } else if (++g.rest_end >= REST_END_SAMPLES) {
    rest = false;
  }
  if (rest == g.resting) return;
  g.resting = rest;
  g.rested = true;
  if (!ip2366_rest(&g_app.s.chip, rest)) g.apply_again = true;
}

static void add_to_graph(uint32_t elapsed_ms)
{
  if (elapsed_ms > 60000UL) elapsed_ms = 60000UL;
  g.graph_sum += (g_app.power_mw / 1000UL) * elapsed_ms;
  g.graph_ms += elapsed_ms;
  while (g.graph_ms >= GRAPH_STEP_MS) {
    uint32_t w = g.graph_sum / g.graph_ms;

    g_app.graph[g_app.graph_head] = w > 250U ? 250U : (uint8_t)w;
    g_app.graph_head = (uint16_t)((g_app.graph_head + 1U) % GRAPH_POINTS);
    g_app.graph_stamp++;
    g.graph_sum -= w * GRAPH_STEP_MS;
    g.graph_ms -= GRAPH_STEP_MS;
  }
}

static void sample(uint32_t now)
{
  uint32_t elapsed = now - g.sample_ms;
  sw6236_metrics_t *m = &g_app.m;
  ip2366_err_t err;
  bool answered;

  g.sample_ms = now;
  run_fan(now);

  /* First of all the settings: after a restart the chip would charge with its own 4.20 V. */
  if (g_app.chip_err == IP2366_OK || now - g.retry_ms >= RETRY_MS) {
    g.retry_ms = now;
    err = g.apply_again ? ip2366_apply(&g_app.s.chip) : ip2366_guard(&g_app.s.chip);
    if (err != IP2366_NO_ANSWER) g.apply_again = false;
    set_chip_error(err);
    answered = err != IP2366_NO_ANSWER;
  } else {
    answered = true;
  }
  if (answered) answered = sw6236_read_metrics(m);

  if (answered) {
    find_charger(m);
    g.lost = 0U;
    m->online = true;
    if (!g_app.known) {
      g_app.known = true;
      gauge_init();
    }
  } else if (g.lost < LOST_SAMPLES) {
    g.lost++;
    m->online = g_app.known && g.lost < LOST_SAMPLES;
  }
  if (!m->online) {
    m->ibat_ma = 0U;
    m->ibus_ma = 0U;
    m->hot = false;
    m->fast_charge = 0U;
  }

  find_state(now);
  if (g.dir == 0) m->ibat_ma = m->ibat_ma < 50U ? 0U : m->ibat_ma;
  g_app.power_mw = (uint32_t)m->vbat_mv * m->ibat_ma / 1000UL;
  if (g_app.known) gauge_update(elapsed);
  add_to_graph(elapsed);
  if (g_app.known) journal_sample(&g_app, now, elapsed, g.dir, m->online && (input_active(m) || output_active(m)), g.low >= 5U);
  run_rest(now);
  find_faults(now);

  if (g_app.known && now - g.save_ms >= (g.dir != 0 ? SAVE_BUSY_MS : SAVE_IDLE_MS)) save();
  g.dirty = true;
}

/* ---- waking the power chip without a charger ---- */

static void start_wake(uint32_t now)
{
  if (g.waking || (g.wake_used && now - g.wake_ms < WAKE_PAUSE_MS)) return;
  g.waking = true;
  g.wake_used = true;
  g.wake_ms = now;
  board_power_wake(true);
}

static void run_wake(uint32_t now)
{
  if (!g.waking || now - g.wake_ms < WAKE_PULSE_MS) return;
  board_power_wake(false);
  g.waking = false;
  g.wake_ms = now;
  g.sample_ms = now - SAMPLE_MS + WAKE_READY_MS;
}

/* ---- ESP8266 ---- */

static bool send_state(void)
{
  const sw6236_metrics_t *m = &g_app.m;
  bool on = m->online;
  uint8_t faults = (uint8_t)(g_app.faults | g.faults_hidden);
  uint8_t phase = (uint8_t)(m->mode_status & 0x07U);
  int32_t v[21];

  v[0] = g_app.percent;
  v[1] = m->vbat_mv;
  v[2] = g.dir < 0 ? -(int32_t)m->ibat_ma : (int32_t)m->ibat_ma;
  v[3] = on ? m->vbus_mv : 0;
  v[4] = on ? m->ibus_ma : 0;
  v[5] = (int32_t)((uint32_t)v[3] * (uint32_t)v[4] / 1000UL);
  v[6] = !on ? 0 : (g_app.state == STATE_CHARGED ? 5 : (phase <= 6U ? phase : 0));
  v[7] = g.dir > 0 ? 1 : (g.dir < 0 ? 2 : 0);
  v[8] = m->ntc_temp_c10;
  v[9] = on && m->chip_temp_ok ? m->chip_temp_c10 : -32768;
  v[10] = ((faults & FAULT_INPUT_OV) ? 1 : 0) | ((faults & FAULT_OVERLOAD) ? 2 : 0) | ((faults & FAULT_SHORT) ? 4 : 0) |
          ((faults & FAULT_TIMEOUT) ? 8 : 0) | (m->hot ? 16 : 0) | ((faults & FAULT_SETTINGS) ? 64 : 0);
  v[11] = !on ? 0 : ((m->fast_charge & 1U) ? 3 : (m->fast_charge != 0U ? 2 : (v[3] >= 4000 ? 1 : 0)));
  v[12] = ip2366_charge_allowed() && !ip2366_charge_blocked();
  v[13] = g_app.s.chip.power;
  v[14] = g_app.s.chip.cells;
  v[15] = 2500 + 10 * g_app.s.chip.vset;
  v[16] = (int32_t)(g.capacity_cmah / 100UL);
  v[17] = (int32_t)(g.remaining_cmah / 100UL);
  v[18] = (int32_t)(g_app.session_ms / 1000UL);
  v[19] = (int32_t)g_app.session_mah;
  v[20] = (int32_t)g_app.session_mwh;
  return link_send('S', v, 21U);
}

static bool send_settings(void)
{
  int32_t v[MENU_WIFI];
  uint8_t i;

  for (i = 0U; i < MENU_WIFI; ++i) v[i] = menu_get(&g_app.s, i);
  return link_send('P', v, MENU_WIFI);
}

/* The icon: 0 none, 1 the ESP is on, 2 Home Assistant */
static void show_wifi(uint8_t state)
{
  if (g_app.wifi != state) g.dirty = true;
  g_app.wifi = state;
}

static void link_command(const link_msg_t *c)
{
  int16_t min;
  int16_t max;

  if (strcmp(c->name, "N") == 0 && c->count >= 1U) {
    g.link_heard_ms = millis();
    if (c->count >= 3U && c->arg[2] > 0) journal_clock((uint32_t)c->arg[2], g.link_heard_ms);
    show_wifi(c->arg[0] == 2 ? 2U : 1U);
  } else if (strcmp(c->name, "CCHG") == 0 && c->count == 1U) {
    (void)ip2366_allow_charge(c->arg[0] != 0);
  } else if (strcmp(c->name, "CSET") == 0 && c->count == 2U) {
    /* The number of cells and the voltage only with the buttons: a mistake there is dangerous. */
    if (c->arg[0] < 0 || c->arg[0] >= (int32_t)MENU_WIFI || c->arg[0] == MENU_CELLS || c->arg[0] == MENU_VOLTAGE) return;
    menu_limits((uint8_t)c->arg[0], &min, &max);
    if (c->arg[1] < min || c->arg[1] > max) return;
    (void)store_value((uint8_t)c->arg[0], (int16_t)c->arg[1]);
    g.dirty = true;
  }
}

/* The ESP costs about 0.8 Ah a day, so it runs only while it is useful. */
static void keep_wifi(uint32_t hold)
{
  uint32_t now = millis();
  uint32_t used = now - g.wifi_ms;

  if (g.wifi_on && used < g.wifi_hold && g.wifi_hold - used >= hold) return;
  g.wifi_ms = now;
  g.wifi_hold = hold;
  if (g.wifi_on) return;
  g.wifi_on = true;
  g.link_heard_ms = now;              /* it needs some seconds to start: show at once that the press worked */
  show_wifi(1U);
  g.link_settings_due = true;
  board_esp_power(true);
}

static void run_wifi(void)
{
  const sw6236_metrics_t *m = &g_app.m;
  bool used = m->online && (input_active(m) || output_active(m));

  if (used && !g.wifi_used) g.wifi_muted = false;
  g.wifi_used = used;
  if (!g.wifi_muted && (g_app.s.wifi == 1U || (used && g_app.s.wifi == 0U))) keep_wifi(WIFI_HOLD_MS);
  if (!g.wifi_on || millis() - g.wifi_ms < g.wifi_hold) return;
  g.wifi_on = false;
  show_wifi(0U);
  board_esp_power(false);
}

/* S2 pressed twice */
static void toggle_wifi(void)
{
  g.wifi_muted = g.wifi_on;
  if (g.wifi_on) g.wifi_hold = 0U;
  else keep_wifi(WIFI_KEY_MS);
}

static void run_link(uint32_t now)
{
  link_msg_t msg;

  while (link_receive(&msg)) {
    if (g.wifi_on) link_command(&msg);
  }
  if (!g.wifi_on) return;
  if (g_app.wifi != 0U && millis() - g.link_heard_ms >= LINK_LOST_MS) {
    show_wifi(0U);
  }
  if (g.link_settings_due || now - g.link_settings_ms >= LINK_SETTINGS_MS) {
    if (send_settings()) {
      g.link_settings_due = false;
      g.link_settings_ms = now;
    }
  } else if (g_app.known && now - g.link_state_ms >= LINK_STATE_MS) {
    if (send_state()) g.link_state_ms = now;
  }
}

/* ---- keys ---- */

static void go_home(void)
{
  g_app.editing = false;              /* an unsaved value is dropped */
  g_app.write_failed = false;
  g_app.page = SCREEN_HOME;
  g_app.screen = SCREEN_HOME;
  g.dirty = true;
}

static void move_menu(int8_t step)
{
  int16_t i = (int16_t)(g_app.menu_index + step);

  if (i < 0 || i >= (int16_t)MENU_COUNT) return;
  g_app.write_failed = false;
  g_app.menu_index = (uint8_t)i;
  /* keep the selected row in the middle where possible */
  i = (int16_t)(i - 2);
  if (i < 0) i = 0;
  if (i > (int16_t)MENU_COUNT - 5) i = (int16_t)MENU_COUNT - 5;
  g_app.menu_top = (uint8_t)i;
}

static void change_value(int8_t step)
{
  int16_t min;
  int16_t max;
  int16_t v = (int16_t)(g_app.edit_value + step);

  menu_limits(g_app.menu_index, &min, &max);
  g_app.edit_value = v < min ? min : (v > max ? max : v);
}

/* The upper button moves up the list and makes a value bigger, the lower one the opposite. */
static void step_key(bool upper)
{
  /* 0.1 Ah a press; held for a while, 1 Ah */
  int8_t step = g_app.menu_index == MENU_CAPACITY && g.repeats >= 15U ? 10 : 1;

  if (g_app.editing) change_value(upper ? step : (int8_t)-step);
  else move_menu(upper ? -1 : 1);
}

static void open_record(void)
{
  if (!store_log_read(g_app.log_index, &g_app.record)) return;
  journal_curve(&g_app.record, g_app.curve, GRAPH_POINTS);
  g_app.screen = SCREEN_RECORD;
}

static void move_log(int8_t step)
{
  int32_t count = (int32_t)store_log_count();
  int32_t i = (int32_t)g_app.log_index + step;
  int32_t top;

  if (i < 0 || i >= count) return;
  g_app.log_index = (uint16_t)i;
  top = i - 2;
  if (top > count - (int32_t)LOG_ROWS) top = count - (int32_t)LOG_ROWS;
  g_app.log_top = (uint16_t)(top < 0 ? 0 : top);
}

static void log_key(key_event_t evt)
{
  if (evt == KEY_EVENT_S1_CLICK) move_log(-1);
  else if (evt == KEY_EVENT_S3_CLICK) move_log(1);
  else if (evt == KEY_EVENT_S2_LONG) go_home();
  else open_record();
}

static void menu_key(key_event_t evt)
{
  g_app.write_failed = false;
  if (evt == KEY_EVENT_S1_CLICK) {
    step_key(true);
  } else if (evt == KEY_EVENT_S3_CLICK) {
    step_key(false);
  } else if (evt == KEY_EVENT_S2_LONG) {
    go_home();
  } else if (g_app.editing) {
    g_app.editing = false;
    g_app.write_failed = !store_value(g_app.menu_index, g_app.edit_value);
  } else if (menu_is_value(g_app.menu_index)) {
    g_app.editing = true;
    g_app.edit_value = menu_get(&g_app.s, g_app.menu_index);
  } else {
    g_app.screen = g_app.menu_index == MENU_RESET ? SCREEN_RESET : SCREEN_ABOUT;
  }
}

/* S2 on the pages: twice for Wi-Fi, so the history opens only when no second press comes */
static void page_click(void)
{
  uint32_t now = millis();

  if (g.click) {
    g.click = false;
    toggle_wifi();
    return;
  }
  g.click = true;
  g.click_ms = now;
  if (g_app.state == STATE_ASLEEP || g_app.state == STATE_NO_OUTPUT) start_wake(now);
}

static void run_click(void)
{
  if (!g.click || millis() - g.click_ms < DOUBLE_MS) return;
  g.click = false;
  if (g_app.screen != SCREEN_HISTORY || g_app.faults != 0U || store_log_count() == 0U) return;
  g_app.log_index = g_app.log_top = 0U;
  g_app.screen = SCREEN_LOG;
  g.dirty = true;
}

static void handle_key(key_event_t evt)
{
  if (evt == KEY_EVENT_NONE) return;
  g.dirty = true;
  if (evt != KEY_EVENT_S2_CLICK || g_app.faults != 0U) g.click = false;

  if (g_app.faults != 0U) {
    /* any key closes the message, S2 also clears the latched fault; the message returns if it happens again */
    if (evt == KEY_EVENT_S2_CLICK) (void)ip2366_clear_faults();
    g.faults_hidden |= g_app.faults;
    g_app.faults = 0U;
    return;
  }
  switch (g_app.screen) {
    case SCREEN_HOME:
    case SCREEN_DETAILS:
    case SCREEN_GRAPH:
    case SCREEN_HISTORY:
      if (evt == KEY_EVENT_S2_LONG) g_app.screen = SCREEN_MENU;
      else if (evt == KEY_EVENT_S2_CLICK) page_click();
      else if (evt == KEY_EVENT_S1_CLICK) g_app.screen = g_app.screen == SCREEN_HOME ? SCREEN_HISTORY : (screen_t)(g_app.screen - 1);
      else if (evt == KEY_EVENT_S3_CLICK) g_app.screen = g_app.screen == SCREEN_HISTORY ? SCREEN_HOME : (screen_t)(g_app.screen + 1);
      if (g_app.screen < SCREEN_MENU) g_app.page = g_app.screen;
      break;
    case SCREEN_MENU:
      menu_key(evt);
      break;
    case SCREEN_LOG:
      log_key(evt);
      break;
    case SCREEN_RECORD:
      if (evt == KEY_EVENT_S2_LONG) go_home();
      else if (evt == KEY_EVENT_S2_CLICK) g_app.screen = SCREEN_LOG;
      else {                          /* the next one without going back */
        move_log(evt == KEY_EVENT_S1_CLICK ? -1 : 1);
        open_record();
      }
      break;
    case SCREEN_RESET:
      if (evt == KEY_EVENT_S2_LONG) {
        factory_reset();
        g_app.screen = SCREEN_HOME;
      } else {
        g_app.screen = SCREEN_MENU;
      }
      break;
    default:
      if (evt == KEY_EVENT_S2_LONG) go_home();
      else g_app.screen = SCREEN_MENU;
      break;
  }
}

static void repeat_key(uint32_t now)
{
  uint8_t key = key_is_pressed(KEY_ID_S3) ? 2U : (key_is_pressed(KEY_ID_S1) ? 1U : 0U);

  if ((g_app.screen != SCREEN_MENU && g_app.screen != SCREEN_LOG) || g_app.faults != 0U) key = 0U;
  if (key != g.repeat_key) {
    g.repeat_key = key;
    g.repeats = 0U;
    g.repeat_ms = now + 450U;
  } else if (key != 0U && (int32_t)(now - g.repeat_ms) >= 0) {
    if (g.repeats < 255U) g.repeats++;
    if (g_app.screen == SCREEN_LOG) move_log(key == 1U ? -1 : 1);
    else step_key(key == 1U);
    g.repeat_ms = now + (g_app.editing ? 80U : 140U);
    g.dirty = true;
  }
}

/* ---- memory for the history ---- */

static void open_memory(void)
{
  g.memory_ms = millis();
  g_app.flash_ok = board_ext_flash_read_id(g_app.flash_id);
  if (!g_app.flash_ok) return;
  store_init(g_app.flash_id);
  if (store_state() == STORE_READY) journal_open();
}

static void run_memory(uint32_t now)
{
  if (!g_app.flash_ok) {
    if (now - g.memory_ms >= MEMORY_AGAIN_MS) open_memory();
  } else if (store_state() == STORE_ERASING && now - g.memory_ms >= 1000U) {
    g.memory_ms = now;
    store_run();
    if (store_state() == STORE_READY) journal_open();
    g.dirty = true;
  }
}

/* ---- main ---- */

static void draw(void)
{
  screen_t screen = g_app.screen;

  if (g_app.faults != 0U) g_app.screen = SCREEN_FAULT;
  screens_draw(&g_app);
  g_app.screen = screen;
}

int main(void)
{
  uint32_t now;

#if defined(APPLICATION) && defined(USER_VECT_TAB_OFFSET)
  SCB->VTOR = FLASH_BASE | USER_VECT_TAB_OFFSET;
  __DSB();
  __ISB();
#endif
  __enable_irq();

  board_clock_init();
  board_systick_init();
  board_gpio_init();
  board_i2c_init();
  backlight_set(false);
  fan_set(false);
  torch_led_set(false);

  /* The settings go to the chip before anything else. */
  (void)app_settings_load(&g_app.s);
  sw6236_defaults(&g_app.m);
  g.capacity_cmah = g_app.s.gauge_capacity_mah * 100UL;
  g_app.minutes_left = 0xFFFFU;
  set_chip_error(ip2366_apply(&g_app.s.chip));

  board_spi_init();
  board_adc_init();
  delay_ms(100);
  st7735_init();
  apply_display();
  keys_init();
  board_uart_init();
  if (g_app.s.wifi != 2U) keep_wifi(WIFI_KEY_MS);
  g_app.page = (screen_t)g_app.s.last_page;
  g_app.screen = g_app.page;
  now = millis();
  g.sample_ms = now;
  g.save_ms = now;
  sample(now);
  if (!g_app.known) {                 /* the battery was just connected: wake the chip before the first picture */
    start_wake(now);
    delay_ms(WAKE_PULSE_MS);
    run_wake(millis());
    delay_ms(WAKE_READY_MS);
    sample(millis());
  }
  draw();
  backlight_set(true);
  open_memory();
  g.activity_ms = millis();

  while (1) {
    key_event_t evt;
    bool pressed;

    keys_poll();
    evt = key_get_event();
    pressed = keys_any_raw_pressed();
    now = millis();

    if (g.dark && pressed) {
      screen_on(now);
      g.swallow_key = true;           /* the first press only wakes the screen */
    }
    if (g.swallow_key) {
      if (pressed) {
        g.activity_ms = now;
      } else {
        g.swallow_key = false;
        keys_init();
      }
    } else {
      if (evt != KEY_EVENT_NONE || pressed) g.activity_ms = now;
      run_click();
      handle_key(evt);
      repeat_key(now);
    }

    run_wake(now);
    if (g.waking) {
      /* no I2C during the pulse */
    } else if (!g.dark) {
      uint32_t period = now - g.activity_ms < KEYS_BUSY_MS ? SAMPLE_DARK_MS : SAMPLE_MS;
      if ((int32_t)(now - g.sample_ms) >= (int32_t)period) sample(now);
    } else {
      uint32_t period = sw6236_irq_is_high() ? SAMPLE_DARK_MS : SAMPLE_ASLEEP_MS;
      if (now - g.sample_ms >= period) sample(now);
    }

    run_wifi();
    now = millis();
    run_link(now);
    run_memory(now);
    if (g.dark && g_app.s.screen_off == 0U) screen_on(now);     /* "never" was chosen in Home Assistant */
    if (g_app.screen >= SCREEN_MENU && now - g.activity_ms >= (g_app.screen >= SCREEN_LOG ? LOG_HOME_MS : MENU_HOME_MS)) go_home();
    if (!g.dark && g_app.s.screen_off != 0U && now - g.activity_ms >= k_screen_off_s[g_app.s.screen_off] * 1000UL) {
      g_app.editing = false;
      st7735_sleep();
      g.dark = true;
    }
    if (g.dark) {
      __WFI();                        /* until the next tick */
    } else {
      turn_fan_icon(now);
      if (g.dirty) {
        g.dirty = false;
        draw();
      }
      if (g.showing) {
        g.showing = false;
        st7735_show();
      }
    }
  }
}