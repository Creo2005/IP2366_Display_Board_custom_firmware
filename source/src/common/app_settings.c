#include "app_settings.h"
#include "project_config.h"
#include "py32f0xx_hal.h"
#include <string.h>

/* Not the magic of the stock firmware: its record has another layout and must never be read as ours. */
#define SETTINGS_MAGIC 0x31445049UL
#define SETTINGS_VERSION 1U

typedef struct {
  uint32_t magic;
  uint16_t version;
  uint16_t length;
  app_settings_t s;
  uint32_t checksum;
} settings_record_t;

typedef char settings_record_fits[(sizeof(settings_record_t) <= FLASH_PAGE_SIZE && sizeof(settings_record_t) % 4U == 0U) ? 1 : -1];

static uint32_t checksum_words(const settings_record_t *record)
{
  const uint32_t *words = (const uint32_t *)record;
  uint32_t sum = 0xA5A55A5AUL;
  uint32_t i;

  for (i = 0; i < ((sizeof(*record) - sizeof(record->checksum)) / sizeof(uint32_t)); ++i) {
    sum ^= words[i] + 0x9E3779B9UL + (sum << 6) + (sum >> 2);
  }
  return sum;
}

void app_settings_defaults(app_settings_t *settings)
{
  memset(settings, 0, sizeof(*settings));
  settings->capacity_mah = DEFAULT_BATTERY_CAPACITY_MAH;
  settings->gauge_capacity_mah = DEFAULT_BATTERY_CAPACITY_MAH;
  ip2366_cfg_defaults(&settings->chip);
  settings->fan_on_temp_c = 60U;
  settings->fan_off_temp_c = 50U;
  settings->brightness = 5U;
  settings->screen_off = 3U;
}

static bool valid(const app_settings_t *s)
{
  return s->capacity_mah >= 1000UL && s->capacity_mah <= 250000UL &&
         s->gauge_capacity_mah >= 1000UL && s->gauge_capacity_mah <= 250000UL &&
         s->gauge_remaining_mah <= s->gauge_capacity_mah &&
         ip2366_cfg_valid(&s->chip) &&
         s->language <= 1U && s->gauge_learned <= 1U && s->percent_by_voltage <= 1U &&
         s->fan_on_temp_c <= 100U && s->fan_off_temp_c <= 100U && s->rotated <= 1U &&
         s->brightness >= 1U && s->brightness <= 5U && s->screen_off < SCREEN_OFF_STEPS &&
         s->temp_offset_c10 >= -100 && s->temp_offset_c10 <= 100 && s->last_page <= 2U;
}

bool app_settings_load(app_settings_t *settings)
{
  const settings_record_t *record = (const settings_record_t *)APP_SETTINGS_FLASH_ADDR;

  if (record->magic != SETTINGS_MAGIC || record->version != SETTINGS_VERSION ||
      record->length != sizeof(*record) || record->checksum != checksum_words(record) ||
      !valid(&record->s)) {
    app_settings_defaults(settings);
    return false;
  }
  *settings = record->s;
  if (settings->wifi > 2U) settings->wifi = 0U;
  return true;
}

bool app_settings_save(const app_settings_t *settings)
{
  uint32_t page[FLASH_PAGE_SIZE / sizeof(uint32_t)];
  settings_record_t record;
  FLASH_EraseInitTypeDef erase = {0};
  uint32_t page_error = 0U;
  bool ok;

  if (!valid(settings)) {
    return false;
  }
  memset(&record, 0, sizeof(record));
  record.magic = SETTINGS_MAGIC;
  record.version = SETTINGS_VERSION;
  record.length = sizeof(record);
  memcpy(&record.s, settings, sizeof(record.s));
  record.checksum = checksum_words(&record);
  if (memcmp(&record, (const void *)APP_SETTINGS_FLASH_ADDR, sizeof(record)) == 0) {
    return true;
  }

  memset(page, 0xFF, sizeof(page));
  memcpy(page, &record, sizeof(record));
  erase.TypeErase = FLASH_TYPEERASE_PAGEERASE;
  erase.PageAddress = APP_SETTINGS_FLASH_ADDR;
  erase.NbPages = 1U;

  HAL_FLASH_Unlock();
  ok = (HAL_FLASH_Erase(&erase, &page_error) == HAL_OK);
  if (ok) {
    ok = (HAL_FLASH_Program(FLASH_TYPEPROGRAM_PAGE, APP_SETTINGS_FLASH_ADDR, page) == HAL_OK);
  }
  HAL_FLASH_Lock();

  return ok && memcmp(&record, (const void *)APP_SETTINGS_FLASH_ADDR, sizeof(record)) == 0;
}