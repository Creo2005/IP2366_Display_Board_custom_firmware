#ifndef APP_SETTINGS_H
#define APP_SETTINGS_H

#include "ip2366_cfg.h"
#include <stdbool.h>
#include <stdint.h>

#define SCREEN_OFF_STEPS 6U

typedef struct {
  uint32_t capacity_mah;
  uint32_t gauge_capacity_mah;
  uint32_t gauge_remaining_mah;
  ip2366_cfg_t chip;
  uint8_t language;           /* 0 English, 1 Ukrainian */
  uint8_t gauge_learned;
  uint8_t percent_by_voltage;
  uint8_t fan_on_temp_c;
  uint8_t fan_off_temp_c;
  uint8_t rotated;
  uint8_t brightness;         /* 1..5, 20% each */
  uint8_t screen_off;         /* 0 never, 5 s, 10 s, 30 s, 1 min, 5 min */
  int8_t temp_offset_c10;
  uint8_t last_page;          /* 0..2 */
  uint8_t wifi;               /* 0 auto, 1 on, 2 off; was padding, zero in older records */
} app_settings_t;

void app_settings_defaults(app_settings_t *settings);
/* False when nothing valid is stored; the settings are the defaults then. */
bool app_settings_load(app_settings_t *settings);
/* Writes flash only when something changed. */
bool app_settings_save(const app_settings_t *settings);

#endif