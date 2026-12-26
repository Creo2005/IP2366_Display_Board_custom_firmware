#include "journal.h"
#include "store.h"
#include <string.h>

#define TRACE_MS       2000U
#define TRACE_GAP_MS   10000U      /* a longer pause: the measurements do not belong together */
#define TRACE_FAULT    150U        /* 5 minutes before a fault */
#define UNPLUG_MS      3000U       /* a charger may drop the voltage while it negotiates */
#define PAUSE_MS       600000UL
#define FAULT_AGAIN_MS 60000UL
#define MIN_MAH        10U         /* less than both is not worth a record */
#define MIN_SECONDS    60U
#define HOUR_MS        3600000UL

static struct {
  log_t rec;                  /* the charge or discharge going on; the totals live here all the time */
  uint32_t start_ms;
  uint32_t ms;                /* rest below a second */
  uint32_t mams;              /* rests below 1 mAh, 1 mWh */
  uint32_t mws;
  uint32_t total_mams;
  uint32_t idle_ms;           /* no current since */
  uint32_t trace_ms;
  uint32_t trace_run;         /* seq where the present run of measurements began */
  uint32_t fault_ms;
  uint32_t time;
  uint32_t time_ms;
  uint8_t fault_bits;
  int8_t total_dir;
  bool active;
  bool idle;
  bool tracing;
  bool had_fault;
  bool had_empty;
} j;

static uint32_t clock_at(uint32_t ms)
{
  return j.time == 0U ? 0U : (uint32_t)((int32_t)j.time + (int32_t)(ms - j.time_ms) / 1000);
}

void journal_clock(uint32_t time, uint32_t now)
{
  j.time = time;
  j.time_ms = now;
}

void journal_open(void)
{
  log_t last;
  uint32_t back;

  for (back = 0U; back < 8U; ++back) {         /* the newest one may be damaged */
    if (!store_log_read(back, &last)) continue;
    /* added: something may have been counted before the memory was ready */
    j.rec.total_in_mah += last.total_in_mah;
    j.rec.total_out_mah += last.total_out_mah;
    j.rec.first_measured_mah = last.first_measured_mah != 0U ? last.first_measured_mah : j.rec.first_measured_mah;
    if (j.rec.measured_mah == 0U) j.rec.measured_mah = last.measured_mah;
    j.rec.measured_runs = (uint16_t)(j.rec.measured_runs + last.measured_runs);
    break;
  }
  j.rec.trace_first = store_trace_next();
  j.trace_run = store_trace_next();
}

void journal_measured(uint32_t mah)
{
  j.rec.measured_mah = mah;
  if (j.rec.first_measured_mah == 0U) j.rec.first_measured_mah = mah;
  j.rec.measured_runs++;
}

void journal_health(const app_t *app, health_t *h)
{
  h->cycles10 = j.rec.total_out_mah / (app->s.capacity_mah / 10U);
  h->measured_mah = j.rec.measured_mah;
}

static int8_t degrees(int16_t c10)
{
  int16_t c = (int16_t)(c10 / 10);
  return (int8_t)(c > 127 ? 127 : (c < -127 ? -127 : c));
}

static int8_t battery_degrees(const app_t *app)
{
  return app->m.online && app->m.chip_temp_ok ? degrees(app->m.chip_temp_c10) : -128;
}

static int16_t signed_ma(const app_t *app, int8_t dir)
{
  int32_t ma = app->m.ibat_ma > 32000U ? 32000 : (int32_t)app->m.ibat_ma;
  return (int16_t)(dir < 0 ? -ma : ma);
}

static void trace(const app_t *app, uint32_t now, int8_t dir)
{
  trace_t t;

  if (!j.tracing || now - j.trace_ms > TRACE_GAP_MS) j.trace_run = store_trace_next();
  j.tracing = true;
  t.vbat_mv = app->m.vbat_mv;
  t.ibat_ma = signed_ma(app, dir);
  t.vbus_mv = app->m.vbus_mv;
  t.ibus_ma = app->m.ibus_ma;
  t.t_board = degrees(app->m.ntc_temp_c10);
  t.t_battery = battery_degrees(app);
  t.percent = app->percent;
  t.state = (uint8_t)((uint8_t)app->state | (app->faults != 0U ? 0x80U : 0U));
  (void)store_trace_add(&t);
}

static void measures(log_t *r, const app_t *app, int8_t dir)
{
  r->vbat_mv = app->m.vbat_mv;
  r->ibat_ma = signed_ma(app, dir);
  r->vbus_mv = app->m.vbus_mv;
  r->ibus_ma = app->m.ibus_ma;
}

static void begin(const app_t *app, uint32_t now, int8_t dir)
{
  log_t *r = &j.rec;

  r->type = dir > 0 ? LOG_CHARGE : LOG_DISCHARGE;
  r->percent_from = app->percent;
  r->seconds = r->mah = r->mwh = 0U;
  r->max_w10 = 0U;
  r->t_board = r->t_battery = -128;
  r->trace_first = store_trace_next();
  j.start_ms = now;
  j.ms = j.mams = j.mws = 0U;
  j.had_fault = j.had_empty = false;
  j.active = true;
}

static void finish(uint8_t why)
{
  log_t *r = &j.rec;

  j.active = false;
  if (r->mah < MIN_MAH && r->seconds < MIN_SECONDS) return;
  r->why = why == END_UNPLUGGED && j.had_empty ? END_EMPTY : (why == END_UNPLUGGED && j.had_fault ? END_FAULT : why);
  r->time = clock_at(j.start_ms);
  r->trace_count = store_trace_next() - r->trace_first;
  (void)store_log_add(r);
}

void journal_sample(const app_t *app, uint32_t now, uint32_t elapsed, int8_t dir, bool port, bool empty)
{
  log_t *r = &j.rec;

  if (j.time != 0U && now - j.time_ms >= HOUR_MS) {        /* keeps the difference small */
    j.time += 3600U;
    j.time_ms += HOUR_MS;
  }
  if (j.active && dir != 0 && (dir > 0) != (r->type == LOG_CHARGE)) finish(END_UNPLUGGED);
  if (!j.active && dir != 0) begin(app, now, dir);
  if (j.active && empty) {
    j.had_empty = true;
    r->percent_to = app->percent;
  }

  if (dir != 0 && app->m.ibat_ma < 30000U) {
    uint32_t w10 = app->power_mw / 100U;
    int8_t t;

    if (elapsed > 60000U) elapsed = 60000U;                /* keeps the products inside 32 bits */
    j.ms += elapsed;
    r->seconds += j.ms / 1000U;
    j.ms %= 1000U;
    j.mams += app->m.ibat_ma * elapsed;
    r->mah += j.mams / HOUR_MS;
    j.mams %= HOUR_MS;
    j.mws += (app->power_mw / 10U) * elapsed / 100U;
    r->mwh += j.mws / 3600U;
    j.mws %= 3600U;
    if (j.total_dir != dir) j.total_mams = 0U;
    j.total_dir = dir;
    j.total_mams += app->m.ibat_ma * elapsed;
    if (dir > 0) r->total_in_mah += j.total_mams / HOUR_MS;
    else r->total_out_mah += j.total_mams / HOUR_MS;
    j.total_mams %= HOUR_MS;

    if (w10 > r->max_w10) r->max_w10 = w10 > 65535U ? 65535U : (uint16_t)w10;
    t = degrees(app->m.ntc_temp_c10);
    if (t > r->t_board) r->t_board = t;
    t = battery_degrees(app);
    if (t > r->t_battery) r->t_battery = t;
    r->percent_to = app->percent;
    measures(r, app, dir);
    if (app->faults != 0U) j.had_fault = true;

    if (!j.tracing || now - j.trace_ms >= TRACE_MS) {
      trace(app, now, dir);
      /* on average exactly 2 s although the measurements come every 0.4 s */
      j.trace_ms = now - j.trace_ms < 2U * TRACE_MS ? j.trace_ms + TRACE_MS : now;
    }
    j.idle = false;
  } else if (j.active) {
    if (!j.idle) j.idle_ms = now;
    j.idle = true;
    if (app->state == STATE_CHARGED) {
      r->percent_to = app->percent;
      finish(END_FULL);
    } else if (now - j.idle_ms >= (port && !j.had_empty ? PAUSE_MS : UNPLUG_MS)) {     /* empty: nothing to wait for */
      finish(END_UNPLUGGED);
    }
  }
}

void journal_fault(const app_t *app, uint32_t now, uint8_t bits)
{
  log_t r = j.rec;                                         /* with the totals */
  int8_t dir = j.active && !j.idle ? (j.rec.type == LOG_CHARGE ? 1 : -1) : 0;

  if (j.fault_bits != 0U && (bits & (uint8_t)~j.fault_bits) == 0U && now - j.fault_ms < FAULT_AGAIN_MS) return;
  j.fault_bits = bits;
  j.fault_ms = now;
  trace(app, now, dir);                                    /* this very moment */
  j.trace_ms = now;
  r.type = LOG_FAULT;
  r.why = bits;
  r.time = clock_at(now);
  r.trace_count = store_trace_next() - j.trace_run;
  if (r.trace_count > TRACE_FAULT) r.trace_count = TRACE_FAULT;
  r.trace_first = store_trace_next() - r.trace_count;
  r.seconds = r.mah = r.mwh = 0U;
  r.max_w10 = 0U;
  r.percent_from = r.percent_to = app->percent;
  r.t_board = degrees(app->m.ntc_temp_c10);
  r.t_battery = battery_degrees(app);
  measures(&r, app, dir);
  (void)store_log_add(&r);
}

void journal_curve(const log_t *log, uint8_t *watts, uint32_t points)
{
  uint32_t i;

  for (i = 0U; i < points; ++i) {
    trace_t t;
    uint32_t w = 0U;

    if (log->trace_count != 0U && store_trace_read(log->trace_first + (log->trace_count - 1U) * i / (points - 1U), &t)) {
      w = (uint32_t)t.vbat_mv * (uint32_t)(t.ibat_ma < 0 ? -t.ibat_ma : t.ibat_ma) / 1000000U;
    }
    watts[i] = w > 250U ? 250U : (uint8_t)w;
  }
}
