#include "sim.h"
#include "app_settings.h"
#include "board.h"
#include <stdio.h>
#include <string.h>

uint32_t millis(void) { return sim_ms; }
static int bad;
#define CHECK(c) do { if (!(c)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static bool safe(void) { return (sim_reg[4] & 7) == 4 && sim_reg[2] == 115 && !(sim_reg[0] & 0x80); }
static bool charging(void) { return sim_reg[0] & 1; }

int main(void)
{
  app_settings_t s, r;
  ip2366_cfg_t c;
  int n, i;

  sim_flash_init();
  /* empty flash, then the stock 1.5 record: both must give 4S 3.65 V */
  CHECK(!app_settings_load(&s) && s.chip.cells == 4 && s.chip.vset == 115 && s.language == 0);
  { uint32_t *f = (uint32_t *)0x0800FC00UL; f[0] = 0x32575053; f[1] = 48u << 16 | 15; memset(f + 2, 0x55, 40); }
  CHECK(!app_settings_load(&s) && s.chip.cells == 4 && s.chip.vset == 115);
  s.chip.iset = 60; s.language = 1;
  CHECK(app_settings_save(&s) && sim_erases == 1);
  CHECK(app_settings_save(&s) && sim_erases == 1);
  CHECK(app_settings_load(&r) && !memcmp(&r, &s, sizeof s));
  *(uint8_t *)0x0800FC20UL ^= 1;
  CHECK(!app_settings_load(&r) && r.chip.vset == 115 && r.chip.cells == 4);
  CHECK(app_settings_save(&s));
  r = s; r.chip.cells = 7; CHECK(!app_settings_save(&r));
  c = s.chip;

  /* fresh chip with 6S 4.20 V */
  sim_chip_reset(); sim_asleep = true;
  CHECK(ip2366_apply(&c) == IP2366_NO_ANSWER);
  sim_asleep = false; sim_unsafe_ms = 0;
  CHECK(ip2366_apply(&c) == IP2366_OK && safe() && charging() && !ip2366_charge_blocked());
  printf("start: charging with wrong values for %u ms\n", sim_unsafe_ms);
  CHECK(sim_unsafe_ms < 100);
  CHECK(sim_reg[3] == 60 && (sim_reg[4] >> 3) == (0xA8 >> 3) && (sim_reg[8] & 3) == 1 && (sim_reg[0x0A] & 31) == 0x0A);
  CHECK((sim_reg[0x0C] & 31) == 0x15 && (sim_reg[0x0C] >> 5) == 4 && (sim_reg[0x17] & 127) == 0x12 && (sim_reg[0x22] & 63) == 1);
  CHECK((sim_reg[0] & 0x1C) == 0x1C && !(sim_reg[0] & 2));

  /* nothing to do: nothing is written */
  n = sim_writes; CHECK(ip2366_guard(&c) == IP2366_OK && sim_writes == n);
  /* full battery: the chip switched its charger off itself, keep it so */
  sim_reg[0] &= 0xFE; sim_reg[0x31] = 0x15;
  CHECK(ip2366_guard(&c) == IP2366_OK && !charging() && sim_writes == n);
  sim_reg[0x31] = 0;

  /* a full battery rests: only the recharge level changes, also when the settings are written again */
  { uint8_t was = sim_reg[8], ctl = sim_reg[0]; CHECK((was >> 2 & 3) == c.recharge + 1);
    CHECK(ip2366_rest(&c, true) && sim_reg[8] == (was & ~0x0C) && sim_reg[0] == ctl); CHECK(ip2366_apply(&c) == IP2366_OK && sim_reg[8] == (was & ~0x0C) && ip2366_all_written());
    sim_asleep = true; CHECK(!ip2366_rest(&c, false)); sim_asleep = false; CHECK(ip2366_apply(&c) == IP2366_OK && sim_reg[8] == was && sim_reg[0] == ctl); }

  /* the chip restarted while running */
  sim_chip_reset(); sim_unsafe_ms = 0;
  CHECK(ip2366_guard(&c) == IP2366_OK && safe() && charging() && sim_unsafe_ms < 100);

  /* a write that never sticks: charging must end up off, and come back by itself later */
  { static const int reg[] = {0x02, 0x04, 0x03}; static const ip2366_err_t e[] = {IP2366_ERR_VOLT, IP2366_ERR_CELLS, IP2366_ERR_CURR};
    for (i = 0; i < 3; i++) {
      sim_chip_reset(); sim_stuck = reg[i]; sim_unsafe_ms = 0;
      CHECK(ip2366_guard(&c) == e[i] && !charging() && ip2366_charge_blocked() && sim_unsafe_ms < 100);
      CHECK(ip2366_guard(&c) == e[i] && !charging());
      sim_stuck = -1;
      CHECK(ip2366_guard(&c) == IP2366_OK && safe() && charging() && !ip2366_charge_blocked());
    } }
  /* even the charger bit cannot be cleared: must be reported as not blocked */
  sim_chip_reset(); sim_stuck = 0;
  CHECK(ip2366_guard(&c) != IP2366_OK && !ip2366_charge_blocked());
  sim_stuck = -1; CHECK(ip2366_guard(&c) == IP2366_OK && safe() && charging());

  /* noisy bus */
  for (i = 2; i < 12; i++) {
    int k; ip2366_err_t e = IP2366_NO_ANSWER;
    sim_chip_reset(); sim_drop = i;
    for (k = 0; k < 40 && e != IP2366_OK; k++) e = ip2366_guard(&c);
    sim_drop = 0; e = ip2366_guard(&c);
    CHECK(e == IP2366_OK && safe() && charging());
  }

  /* another cell count and voltage chosen in the menu */
  c.cells = 3; c.vset = 170; CHECK(ip2366_apply(&c) == IP2366_OK && (sim_reg[4] & 7) == 3 && sim_reg[2] == 170 && charging());
  CHECK(ip2366_clear_faults());
  printf(bad ? "%d checks failed\n" : "restore: all checks passed\n", bad);
  return bad != 0;
}