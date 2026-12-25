#include "ip2366_cfg.h"
#include "board.h"
#include "sw6236.h"

#define REG_CTL0      0x00U
#define CTL0_LOAD     0x80U  /* reload chip defaults on every wake */
#define CTL0_RESET    0x40U  /* write 1 = reset, never write it back */
#define CTL0_CHARGER  0x01U
#define REG_VSET      0x02U
#define REG_ISET      0x03U
#define REG_CELLS     0x04U
#define REG_TRICKLE   0x06U
#define REG_STOP      0x08U
#define REG_LOW_BAT   0x0AU
#define REG_OUTPUT    0x0BU
#define REG_POWER     0x0CU
#define REG_NTC       0x17U
#define REG_TYPEC     0x22U
#define REG_STATE0    0x31U
#define REG_FAULT     0x38U
#define REG_VERSION   0x39U

#define OLD_CHIP      0xFFU

static uint8_t g_revision;   /* 0 = not known yet */
static bool g_failed;        /* the last apply failed */
static bool g_blocked;       /* we switched charging off and saw it off */
static bool g_incomplete;    /* a less important setting did not stick */
static bool g_user_off;      /* the user switched charging off */
static bool g_started;       /* applied at least once since power-up */
static bool g_rest;          /* no recharging for now */

void ip2366_cfg_defaults(ip2366_cfg_t *cfg)
{
  cfg->cells = 4U;           /* 4S LiFePO4, 3.65 V */
  cfg->vset = 115U;
  cfg->iset = 97U;
  cfg->trickle = 4U;
  cfg->stop = 2U;
  cfg->recharge = 1U;
  cfg->low_bat = 4U;
  cfg->output_en = 1U;
  cfg->power = 4U;
  cfg->typec = 2U;
  cfg->ntc_en = 1U;
}

bool ip2366_cfg_valid(const ip2366_cfg_t *cfg)
{
  return cfg->cells >= 2U && cfg->cells <= 6U &&
         cfg->vset >= 100U && cfg->vset <= 190U &&
         cfg->iset >= 10U && cfg->iset <= 97U &&
         cfg->trickle >= 2U && cfg->trickle <= 20U &&
         cfg->stop >= 1U && cfg->stop <= 15U &&
         cfg->recharge <= 2U && cfg->low_bat <= 7U && cfg->output_en <= 1U &&
         cfg->power <= 5U && cfg->typec <= 2U && cfg->ntc_en <= 1U;
}

uint8_t ip2366_revision(void)
{
  return g_revision;
}

bool ip2366_charge_blocked(void)
{
  return g_blocked;
}

bool ip2366_all_written(void)
{
  return !g_incomplete;
}

bool ip2366_present(void)
{
  uint8_t value;
  uint8_t i;

  if (sw6236_read_reg(REG_VERSION, &value) && value != 0x00U && value != 0xFFU) {
    g_revision = value;
    return true;
  }
  if (g_revision != 0U && g_revision != OLD_CHIP) {
    return false;
  }
  /* Old chips have no version register: take five valid charge voltages in a row instead. */
  for (i = 0U; i < 5U; ++i) {
    if (!sw6236_read_reg(REG_VSET, &value) || value == 0U || value > 190U) {
      return false;
    }
    delay_ms(20);
  }
  g_revision = OLD_CHIP;
  return true;
}

/* Changes only the masked bits, reads them back, retries. */
static bool set_bits(uint8_t reg, uint8_t mask, uint8_t value)
{
  uint8_t now;
  uint8_t i;

  for (i = 0U; i < 5U; ++i) {
    if (sw6236_read_reg(reg, &now)) {
      if (reg == REG_CTL0) {
        now &= (uint8_t)~CTL0_RESET;
      }
      if ((now & mask) == value) {
        return true;
      }
      (void)sw6236_write_reg(reg, (uint8_t)((now & (uint8_t)~mask) | value));
    }
    delay_ms(20);
  }
  return sw6236_read_reg(reg, &now) && (now & mask) == value;
}

static bool write_stop(const ip2366_cfg_t *cfg)
{
  /* recharge code 0: never, 1..3: 50/100/200 mV per cell below full */
  return set_bits(REG_STOP, 0xFCU, (uint8_t)((cfg->stop << 4) | (g_rest ? 0U : (cfg->recharge + 1U) << 2)));
}

typedef enum { MATCH, MISMATCH, UNREADABLE } match_t;

/* Only what makes charging dangerous when it is wrong. */
static match_t check_critical(const ip2366_cfg_t *cfg)
{
  uint8_t ctl0 = 0U;
  uint8_t cells = cfg->cells;
  uint8_t vset;
  uint8_t iset;

  if (!sw6236_read_reg(REG_VSET, &vset) || !sw6236_read_reg(REG_ISET, &iset)) {
    return UNREADABLE;
  }
  if (g_revision != OLD_CHIP && (!sw6236_read_reg(REG_CTL0, &ctl0) || !sw6236_read_reg(REG_CELLS, &cells))) {
    return UNREADABLE;
  }
  return ((ctl0 & CTL0_LOAD) == 0U && (cells & 0x07U) == cfg->cells &&
          vset == cfg->vset && iset == cfg->iset) ? MATCH : MISMATCH;
}

ip2366_err_t ip2366_apply(const ip2366_cfg_t *cfg)
{
  static const uint8_t typec_code[] = {0x00U, 0x40U, 0xC0U};
  ip2366_err_t err = IP2366_OK;
  match_t state;
  bool was_blocked = g_failed || g_blocked || !g_started;
  bool changed;
  bool ok;
  uint8_t value;

  if (!ip2366_present()) {
    return IP2366_NO_ANSWER;
  }
  state = check_critical(cfg);
  if (state == UNREADABLE) {
    return IP2366_NO_ANSWER;
  }
  changed = state == MISMATCH;
  if (changed) {
    g_blocked = set_bits(REG_CTL0, CTL0_CHARGER, 0U);
    if (g_revision != OLD_CHIP) {
      if (!set_bits(REG_CTL0, CTL0_LOAD, 0U)) err = IP2366_ERR_LOAD;
      if (!set_bits(REG_CELLS, 0x07U, cfg->cells)) err = IP2366_ERR_CELLS;
    }
    if (!set_bits(REG_VSET, 0xFFU, cfg->vset)) err = IP2366_ERR_VOLT;
    if (!set_bits(REG_ISET, 0xFFU, cfg->iset) && err == IP2366_OK) err = IP2366_ERR_CURR;
    /* All of them once more: a restart in the middle would undo the first ones. */
    if (err == IP2366_OK && check_critical(cfg) != MATCH) err = IP2366_ERR_VOLT;
  }

  ok = set_bits(REG_TRICKLE, 0xFFU, cfg->trickle);
  ok = write_stop(cfg) && ok;
  ok = set_bits(REG_LOW_BAT, 0xE0U, (uint8_t)(cfg->low_bat << 5)) && ok;
  ok = set_bits(REG_POWER, 0xE0U, (uint8_t)(cfg->power << 5)) && ok;
  ok = set_bits(REG_NTC, 0x80U, cfg->ntc_en ? 0x80U : 0U) && ok;
  ok = set_bits(REG_TYPEC, 0xC0U, typec_code[cfg->typec]) && ok;
  ok = set_bits(REG_OUTPUT, 0x80U, cfg->output_en ? 0x80U : 0U) && ok;
  g_incomplete = !ok;

  g_failed = err != IP2366_OK;
  if (g_failed) {
    g_blocked = set_bits(REG_CTL0, CTL0_CHARGER, 0U);
    return err;
  }
  g_started = true;
  /* The chip itself clears the charger bit when the battery is full: leave that alone. */
  if (g_user_off) {
    g_blocked = false;
    return set_bits(REG_CTL0, CTL0_CHARGER, 0U) ? IP2366_OK : IP2366_NO_ANSWER;
  }
  if (changed || (was_blocked && !(sw6236_read_reg(REG_STATE0, &value) && (value & 0x10U)))) {
    g_blocked = !set_bits(REG_CTL0, CTL0_CHARGER, CTL0_CHARGER);
  }
  return IP2366_OK;
}

ip2366_err_t ip2366_guard(const ip2366_cfg_t *cfg)
{
  match_t state = g_revision == 0U ? MISMATCH : check_critical(cfg);

  if (state == UNREADABLE) {
    return IP2366_NO_ANSWER;
  }
  if (state == MATCH && g_started && !g_failed && !g_blocked) {
    if (g_user_off && !set_bits(REG_CTL0, CTL0_CHARGER, 0U)) return IP2366_NO_ANSWER;
    return IP2366_OK;
  }
  return ip2366_apply(cfg);
}

bool ip2366_charge_allowed(void)
{
  return !g_user_off;
}

bool ip2366_allow_charge(bool allow)
{
  bool was_off = g_user_off;

  g_user_off = !allow;
  if (!allow) return set_bits(REG_CTL0, CTL0_CHARGER, 0U);
  /* On again only after our own switch-off, and never while the settings are not confirmed. */
  if (!was_off || g_failed || g_blocked || !g_started) return true;
  g_blocked = !set_bits(REG_CTL0, CTL0_CHARGER, CTL0_CHARGER);     /* the guard tries again */
  return !g_blocked;
}

bool ip2366_rest(const ip2366_cfg_t *cfg, bool rest)
{
  g_rest = rest;
  return write_stop(cfg);
}

bool ip2366_clear_faults(void)
{
  return sw6236_write_reg(REG_FAULT, 0x30U);
}