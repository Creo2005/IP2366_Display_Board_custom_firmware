#ifndef IP2366_CFG_H
#define IP2366_CFG_H

#include <stdbool.h>
#include <stdint.h>

/* Values as the menu shows them; ip2366_cfg.c knows the registers. */
typedef struct {
  uint8_t cells;        /* 2..6 in series */
  uint8_t vset;         /* per cell: 2500 + 10 * vset mV */
  uint8_t iset;         /* 0.1 A */
  uint8_t trickle;      /* 50 mA */
  uint8_t stop;         /* 50 mA */
  uint8_t recharge;     /* 0..2: 50/100/200 mV per cell below full */
  uint8_t low_bat;      /* 2500 + 100 * n mV per cell */
  uint8_t output_en;
  uint8_t power;        /* 0..5: 30/45/60/65/100/140 W */
  uint8_t typec;        /* 0 sink, 1 source, 2 both */
  uint8_t ntc_en;       /* battery temperature protection */
} ip2366_cfg_t;

typedef enum {
  IP2366_OK = 0,
  IP2366_NO_ANSWER,     /* nothing was changed */
  IP2366_ERR_LOAD,      /* the chip still reloads its own defaults */
  IP2366_ERR_CELLS,
  IP2366_ERR_VOLT,
  IP2366_ERR_CURR
} ip2366_err_t;

void ip2366_cfg_defaults(ip2366_cfg_t *cfg);
bool ip2366_cfg_valid(const ip2366_cfg_t *cfg);

bool ip2366_present(void);
/* 1=B, 2=C, 3=D; 0xFF: old chip, its cell count is set by hardware. */
uint8_t ip2366_revision(void);

/* Writes the settings and reads them back. While cells, voltage or current are wrong, charging is off. */
ip2366_err_t ip2366_apply(const ip2366_cfg_t *cfg);
/* Cheap check to call often: the chip may have restarted with 4.20 V. Re-applies everything on a mismatch. */
ip2366_err_t ip2366_guard(const ip2366_cfg_t *cfg);
/* True when the last apply failed and charging was confirmed off. */
bool ip2366_charge_blocked(void);
/* False when the last apply could not write one of the other settings. */
bool ip2366_all_written(void);
bool ip2366_clear_faults(void);
/* Charging switched off by the user (from Home Assistant). Not stored: it is allowed again after a restart. */
bool ip2366_allow_charge(bool allow);
bool ip2366_charge_allowed(void);
/* True: a full battery is left alone although its voltage falls below the recharge level. Not stored.
   False when the chip did not take it; the next ip2366_apply() writes it then. */
bool ip2366_rest(const ip2366_cfg_t *cfg, bool rest);

#endif