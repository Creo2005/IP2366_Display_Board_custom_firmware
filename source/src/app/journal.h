#ifndef JOURNAL_H
#define JOURNAL_H

#include "app.h"

/* Keeps the history: every charge, discharge and fault, the capacity and the cycles of the battery. */
void journal_open(void);                                   /* once the memory is ready */
/* After every measurement. dir: 1 charge, -1 discharge; port: something is connected; empty: the lower limit is reached. */
void journal_sample(const app_t *app, uint32_t now, uint32_t elapsed, int8_t dir, bool port, bool empty);
void journal_fault(const app_t *app, uint32_t now, uint8_t bits);
void journal_measured(uint32_t mah);                       /* a whole run between full and empty */
void journal_clock(uint32_t time, uint32_t now);           /* local seconds since 1970 */

typedef struct {
  uint32_t cycles10;          /* tenths */
  uint32_t measured_mah;      /* 0 = not yet */
} health_t;
/* The power over the time of a record, in W, evenly spread. */
void journal_curve(const log_t *log, uint8_t *watts, uint32_t points);
void journal_health(const app_t *app, health_t *h);

#endif
