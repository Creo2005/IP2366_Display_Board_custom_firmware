#ifndef STORE_H
#define STORE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The journal in the SPI flash (25-series, 1..16 MB) next to the MCU.
 * Sector 0 holds the mark of this layout, then a ring of finished charges, discharges and faults,
 * the rest is a ring of measurements. A chip with other content is erased once.
 */
#define LOG_CHARGE    1U
#define LOG_DISCHARGE 2U
#define LOG_FAULT     3U

#define END_UNPLUGGED 0U
#define END_FULL      1U
#define END_EMPTY     2U
#define END_FAULT     3U

typedef struct {
  uint32_t seq;               /* place in the ring, never repeats */
  uint32_t time;              /* start (fault: the moment), local seconds since 1970, 0 = unknown */
  uint32_t trace_first;       /* measurements that belong to it */
  uint32_t trace_count;
  uint32_t seconds;
  uint32_t mah;
  uint32_t mwh;
  uint32_t total_in_mah;      /* sums up to and including this record */
  uint32_t total_out_mah;
  uint32_t measured_mah;      /* last capacity measured between full and empty, 0 = never */
  uint32_t first_measured_mah;
  uint16_t measured_runs;
  uint16_t max_w10;
  uint16_t vbat_mv;           /* at the end */
  int16_t ibat_ma;
  uint16_t vbus_mv;
  uint16_t ibus_ma;
  uint8_t type;
  uint8_t percent_from;
  uint8_t percent_to;
  uint8_t why;                /* END_x, for a fault its FAULT_x bits */
  int8_t t_board;             /* the highest, fault: at the moment */
  int8_t t_battery;           /* -128 = unknown */
  uint16_t crc;
} log_t;

typedef struct {
  uint16_t vbat_mv;
  int16_t ibat_ma;            /* minus: discharge */
  uint16_t vbus_mv;
  uint16_t ibus_ma;
  int8_t t_board;
  int8_t t_battery;
  uint8_t percent;
  uint8_t state;              /* state_t, 0x80 = with a fault */
  uint32_t seq;
} trace_t;

typedef enum { STORE_NONE = 0, STORE_ERASING, STORE_READY } store_state_t;

void store_init(const uint8_t id[3]);
void store_run(void);         /* waits for the end of the first erase */
store_state_t store_state(void);

uint32_t store_log_count(void);
bool store_log_read(uint32_t back, log_t *log);       /* 0 = the newest */
bool store_log_add(log_t *log);                       /* fills in seq and crc */

uint32_t store_trace_next(void);                      /* seq of the next measurement */
bool store_trace_read(uint32_t seq, trace_t *trace);
bool store_trace_add(trace_t *trace);

#endif
