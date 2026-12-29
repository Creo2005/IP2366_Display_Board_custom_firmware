#ifndef APP_H
#define APP_H

#include "app_settings.h"
#include "store.h"
#include "sw6236.h"

typedef enum {
  SCREEN_HOME = 0,
  SCREEN_DETAILS,
  SCREEN_GRAPH,
  SCREEN_HISTORY,
  SCREEN_MENU,           /* from here on: not a page */
  SCREEN_ABOUT,
  SCREEN_RESET,
  SCREEN_LOG,
  SCREEN_RECORD,
  SCREEN_FAULT
} screen_t;

typedef enum {
  MENU_LANGUAGE = 0,
  MENU_CELLS,
  MENU_VOLTAGE,
  MENU_CURRENT,
  MENU_POWER,
  MENU_TRICKLE,
  MENU_STOP,
  MENU_RECHARGE,
  MENU_LOW_BATTERY,
  MENU_OUTPUT,
  MENU_TYPEC,
  MENU_NTC,
  MENU_CAPACITY,
  MENU_PERCENT,
  MENU_BRIGHTNESS,
  MENU_SCREEN_OFF,
  MENU_FAN_ON,
  MENU_FAN_OFF,
  MENU_TEMP_OFFSET,
  MENU_ROTATION,
  MENU_WIFI,            /* from here on unknown to the ESP */
  MENU_RESET,
  MENU_ABOUT,
  MENU_COUNT
} menu_item_t;

typedef enum {
  STATE_STANDBY = 0,
  STATE_ASLEEP,       /* the chip does not answer */
  STATE_CONNECTED,    /* charger present, not charging */
  STATE_CHARGING,
  STATE_CHARGED,
  STATE_DISCHARGING,
  STATE_BLOCKED,      /* settings could not be written, charging is off */
  STATE_NO_OUTPUT     /* a device is connected, but the chip gives it no voltage */
} state_t;

#define FAULT_SHORT    0x01U
#define FAULT_OVERLOAD 0x02U
#define FAULT_INPUT_OV 0x04U
#define FAULT_TIMEOUT  0x08U
#define FAULT_SETTINGS 0x10U

#define FAN_PICTURES 4U       /* a third of a turn, there are three blades */
#define GRAPH_POINTS 278U     /* one per pixel, 30 minutes together */

typedef struct {
  app_settings_t s;
  sw6236_metrics_t m;
  state_t state;
  bool known;                 /* the chip answered at least once: the percent is real */
  uint8_t percent;
  uint32_t power_mw;          /* battery side */
  uint16_t minutes_left;      /* to full or to empty, 0xFFFF = unknown */
  uint32_t session_mah;       /* this charge or discharge */
  uint32_t session_ms;
  uint32_t session_mwh;
  int8_t session_dir;

  screen_t screen;
  screen_t page;              /* home, details, graph or history */
  uint8_t menu_index;
  uint8_t menu_top;
  bool editing;
  int16_t edit_value;
  bool write_failed;          /* the last changed setting did not reach the chip */
  ip2366_err_t chip_err;
  uint8_t faults;             /* confirmed and not dismissed */
  uint8_t flash_id[3];
  bool flash_ok;
  uint8_t wifi;               /* 0 none, 1 Wi-Fi, 2 Home Assistant */
  uint8_t fan;                /* 0 off, 1..FAN_PICTURES the picture of the turning fan */

  uint8_t graph[GRAPH_POINTS];
  uint16_t graph_head;
  uint32_t graph_stamp;

  uint16_t log_index;         /* selected in the history, 0 = the newest */
  uint16_t log_top;
  log_t record;               /* the opened one and its curve */
  uint8_t curve[GRAPH_POINTS];
} app_t;

int16_t menu_get(const app_settings_t *s, uint8_t item);
void menu_set(app_settings_t *s, uint8_t item, int16_t value);
void menu_limits(uint8_t item, int16_t *min, int16_t *max);

extern const uint16_t k_screen_off_s[SCREEN_OFF_STEPS];

void screens_draw(const app_t *app);
void screens_reset(void);     /* repaint everything next time */

#endif