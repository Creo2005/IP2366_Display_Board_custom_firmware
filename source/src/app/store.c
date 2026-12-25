#include "store.h"
#include "board.h"
#include <stddef.h>
#include <string.h>

#define SECTOR      4096UL
#define LOG_START   1UL           /* sectors */
#define LOG_SECTORS 64UL
#define TRACE_START (LOG_START + LOG_SECTORS)
#define WAIT_MS     1000U         /* a sector is erased in 45..400 ms */
#define BLANK       0xFFFFFFFFUL

typedef struct {
  uint32_t start;                 /* sector */
  uint32_t sectors;
  uint32_t next;                  /* seq */
  uint8_t size;                   /* of a record: 16 or 64, seq at seq_at */
  uint8_t seq_at;
  uint8_t per_shift;              /* log2 of the records in a sector */
} ring_t;

static const char k_mark[8] = {'I', 'P', '2', '3', '6', '6', 'J', '1'};
static store_state_t g_state;
static ring_t g_log = {LOG_START, LOG_SECTORS, 0U, sizeof(log_t), offsetof(log_t, seq), 6U};
static ring_t g_trace = {TRACE_START, 0U, 0U, sizeof(trace_t), offsetof(trace_t, seq), 8U};

typedef char log_is_64_bytes[sizeof(log_t) == 64U ? 1 : -1];
typedef char trace_is_16_bytes[sizeof(trace_t) == 16U ? 1 : -1];

/* ---- the chip ---- */

static void command(uint8_t cmd)
{
  board_flash_select(true);
  (void)board_flash_transfer(cmd);
  board_flash_select(false);
}

static bool busy(void)
{
  uint8_t s;

  board_flash_select(true);
  (void)board_flash_transfer(0x05U);
  s = board_flash_transfer(0xFFU);
  board_flash_select(false);
  return (s & 1U) != 0U;
}

static bool wait_ready(void)
{
  uint32_t t = millis();

  while (busy()) {
    if (millis() - t > WAIT_MS) return false;
    delay_ms(1U);
  }
  return true;
}

static void address(uint8_t cmd, uint32_t at)
{
  board_flash_select(true);
  (void)board_flash_transfer(cmd);
  (void)board_flash_transfer((uint8_t)(at >> 16));
  (void)board_flash_transfer((uint8_t)(at >> 8));
  (void)board_flash_transfer((uint8_t)at);
}

static bool read_at(uint32_t at, void *to, uint32_t n)
{
  uint8_t *p = (uint8_t *)to;

  if (!wait_ready()) return false;
  address(0x03U, at);
  while (n-- != 0U) *p++ = board_flash_transfer(0xFFU);
  board_flash_select(false);
  return true;
}

/* Inside one 256-byte page. */
static bool write_at(uint32_t at, const void *from, uint32_t n)
{
  const uint8_t *p = (const uint8_t *)from;

  if (!wait_ready()) return false;
  command(0x06U);
  address(0x02U, at);
  while (n-- != 0U) (void)board_flash_transfer(*p++);
  board_flash_select(false);
  return true;
}

static void erase_sector(uint32_t sector)     /* goes on by itself, the next access waits */
{
  if (!wait_ready()) return;
  command(0x06U);
  address(0x20U, sector * SECTOR);
  board_flash_select(false);
}

static bool is_blank(uint32_t at, uint32_t n)
{
  bool blank = true;

  if (!wait_ready()) return false;
  address(0x03U, at);
  while (n-- != 0U && blank) blank = board_flash_transfer(0xFFU) == 0xFFU;
  board_flash_select(false);
  return blank;
}

/* ---- rings ---- */

static uint32_t slots(const ring_t *r) { return r->sectors << r->per_shift; }
static uint32_t place(const ring_t *r, uint32_t seq) { return r->start * SECTOR + (seq % slots(r)) * r->size; }

static void find_end(ring_t *r)
{
  uint32_t per = 1UL << r->per_shift;
  uint32_t best = BLANK;
  uint32_t seq;
  uint32_t i;

  for (i = 0U; i < r->sectors; ++i) {
    if (!read_at((r->start + i) * SECTOR + r->seq_at, &seq, 4U)) return;
    if (seq != BLANK && seq % slots(r) == i << r->per_shift && (best == BLANK || seq > best)) best = seq;
  }
  if (best == BLANK) {
    r->next = 0U;
  } else {
    i = per;                                   /* after the last used place, also a half-written one */
    while (i > 1U && is_blank(place(r, best + i - 1U), r->size)) i--;
    r->next = best + i;
  }
  if ((r->next & (per - 1U)) == 0U && !is_blank(place(r, r->next), SECTOR)) erase_sector(place(r, r->next) / SECTOR);
}

static bool append(ring_t *r, const void *record)
{
  if (g_state != STORE_READY || !write_at(place(r, r->next), record, r->size)) return false;
  r->next++;
  if ((r->next & ((1UL << r->per_shift) - 1U)) == 0U) erase_sector(place(r, r->next) / SECTOR);     /* in advance */
  return true;
}

static uint16_t checksum(const log_t *log)
{
  const uint8_t *p = (const uint8_t *)log;
  uint16_t crc = 0xFFFFU;
  uint32_t n;
  uint8_t i;

  for (n = 0U; n < offsetof(log_t, crc); ++n) {
    crc ^= (uint16_t)((uint16_t)p[n] << 8);
    for (i = 0U; i < 8U; ++i) crc = (uint16_t)((crc & 0x8000U) ? (crc << 1) ^ 0x1021U : crc << 1);
  }
  return crc;
}

/* ---- for the program ---- */

static void open_rings(void)
{
  g_state = STORE_READY;
  find_end(&g_log);
  find_end(&g_trace);
}

void store_init(const uint8_t id[3])
{
  char mark[sizeof(k_mark)];

  if (id[2] < 0x14U || id[2] > 0x18U) return;
  g_trace.sectors = (1UL << id[2]) / SECTOR - TRACE_START;
  if (!wait_ready()) {                         /* restarted in the middle of the first erase */
    g_state = STORE_ERASING;
    return;
  }
  if (!read_at(0U, mark, sizeof(mark))) return;
  if (memcmp(mark, k_mark, sizeof(mark)) == 0) {
    open_rings();
    return;
  }
  command(0x06U);
  command(0xC7U);                              /* the whole chip, up to 200 s */
  g_state = STORE_ERASING;
}

void store_run(void)
{
  if (g_state != STORE_ERASING || busy()) return;
  /* the mark comes last: a broken erase starts again */
  if (!is_blank(0U, SECTOR) || !write_at(0U, k_mark, sizeof(k_mark))) {
    g_state = STORE_NONE;
    return;
  }
  open_rings();
}

store_state_t store_state(void) { return g_state; }

uint32_t store_log_count(void)
{
  uint32_t most = slots(&g_log) - (1UL << g_log.per_shift);

  if (g_state != STORE_READY) return 0U;
  return g_log.next < most ? g_log.next : most;
}

bool store_log_read(uint32_t back, log_t *log)
{
  uint32_t seq = g_log.next - 1U - back;

  if (back >= store_log_count() || !read_at(place(&g_log, seq), log, sizeof(*log))) return false;
  return log->seq == seq && log->crc == checksum(log);
}

bool store_log_add(log_t *log)
{
  log->seq = g_log.next;
  log->crc = checksum(log);
  return append(&g_log, log);
}

uint32_t store_trace_next(void) { return g_trace.next; }

bool store_trace_read(uint32_t seq, trace_t *trace)
{
  if (g_state != STORE_READY || seq >= g_trace.next || !read_at(place(&g_trace, seq), trace, sizeof(*trace))) return false;
  return trace->seq == seq;
}

bool store_trace_add(trace_t *trace)
{
  trace->seq = g_trace.next;
  return append(&g_trace, trace);
}

#ifdef SIM
void store_test_reset(void)
{
  g_state = STORE_NONE;
  g_log.next = g_trace.next = 0U;
}
#endif
