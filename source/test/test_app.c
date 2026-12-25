/* Runs the whole program against the simulated chip and panel; saves screenshots as .ppm to $SHOTS. */
#include "sim.h"
#include "app.h"
#include "board.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

int app_main(void);
extern app_t g_app;
static int bad;
static uint32_t until;
#define CHECK(c) do { if (!(c)) { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

/* the script runs on its own stack and goes on after ms of simulated time */
static ucontext_t prog, script;
static void WAIT(uint32_t ms) { until = sim_ms + ms; swapcontext(&script, &prog); }
static void WAKE(void) { if (!sim_light) { sim_down[1] = true; WAIT(50); sim_down[1] = false; WAIT(1200); } }
static void KEY(int e) { WAKE(); sim_key = e; WAIT(250); }

static void shot(const char *name)
{
  char p[300]; FILE *f; int x, y;
  if (!getenv("SHOTS")) return;
  snprintf(p, sizeof p, "%s/%s.ppm", getenv("SHOTS"), name);
  f = fopen(p, "wb"); fprintf(f, "P6 320 172 255\n");
  for (y = 0; y < 172; y++) for (x = 0; x < 320; x++) { uint16_t c = sim_fb[y][x]; int r = c >> 11, g = c >> 5 & 63, b = c & 31; fputc(r << 3 | r >> 2, f); fputc(g << 2 | g >> 4, f); fputc(b << 3 | b >> 2, f); }
  fclose(f);
}
static void reg16(int r, int v) { sim_reg[r] = (uint8_t)v; sim_reg[r + 1] = (uint8_t)(v >> 8); }
static void measures(int vb, int ib, int vs, int is) { reg16(0x50, vb); reg16(0x6E, ib); reg16(0x52, vs); reg16(0x70, is); reg16(0x74, vs / 10 * is / 1000); reg16(0x78, 830); }
static void charge(void) { sim_reg[0x31] = 0x22; sim_reg[0x33] = 0x86; sim_reg[0x34] = 0x90; measures(13420, 5870, 20050, 4120); }
static void discharge(void) { sim_reg[0x31] = 0x08; sim_reg[0x33] = 0; sim_reg[0x34] = 0x60; measures(12960, 3100, 15010, 2550); }
static void idle(void) { sim_reg[0x31] = 0; sim_reg[0x33] = 0; sim_reg[0x34] = 0; measures(13300, 12, 0, 0); }
static bool safe(void) { return (sim_reg[4] & 7) == 4 && sim_reg[2] == 115 && !(sim_reg[0] & 0x80); }
static char nm[40];
static const char *name(const char *s, int uk) { snprintf(nm, sizeof nm, "%s-%s", s, uk ? "uk" : "en"); return nm; }

static int uk, i, erases;
static uint32_t t0;

static int field(int line, int n) { const char *p = sim_tx[line]; while (n-- && p) { p = strchr(p, ','); if (p) p++; } return p ? atoi(p) : -99999; }
static void link_test(void)
{
  int n = sim_lines[0], p = sim_lines[1]; app_settings_t s;
  charge(); WAIT(20000); CHECK(sim_lines[0] - n >= 17 && sim_lines[0] - n <= 21 && sim_lines[1] - p >= 2 && sim_lines[1] - p <= 3);
  printf("app: to ESP %s\napp: to ESP %s\n", sim_tx[0], sim_tx[1]);
  { const char *c; int k = 0; for (c = sim_tx[0]; *c; c++) k += *c == ','; CHECK(k == 22); for (k = 0, c = sim_tx[1]; *c; c++) k += *c == ','; CHECK(k == 21); }
  CHECK(field(0, 1) == 1 && field(0, 3) == 13420 && field(0, 4) == 5870 && field(0, 5) == 20050 && field(0, 6) == 4120 && field(0, 7) == 82606);
  CHECK(field(0, 8) == 2 && field(0, 9) == 1 && field(0, 12) == 0 && field(0, 13) == 3 && field(0, 14) == 1 && field(0, 15) == 4 && field(0, 16) == 4 && field(0, 17) == 3650);
  discharge(); WAIT(3000); CHECK(field(0, 4) == -3100 && field(0, 9) == 2); charge(); WAIT(3000);
  /* Wi-Fi icon */
  sim_rx("N,2,-61,1798000000"); WAKE(); WAIT(500); CHECK(g_app.wifi == 2); shot("g-wifi"); WAIT(13000); CHECK(g_app.wifi == 0);
  sim_rx("N,1,-61,0"); WAIT(500); CHECK(g_app.wifi == 1); sim_rx("N,7,0,0"); WAIT(500); CHECK(g_app.wifi == 0);
  /* settings from Home Assistant: stored, written to the chip and reported back at once */
  sim_rx("C,SET,3,45"); sim_rx("C,SET,4,3"); sim_rx("C,SET,12,123"); sim_rx("C,SET,18,-15"); WAIT(1500);
  CHECK(sim_reg[3] == 45 && (sim_reg[0x0C] >> 5) == 3 && safe() && (sim_reg[0] & 1)); CHECK(field(1, 5) == 45 && field(1, 6) == 3 && field(1, 14) == 123 && field(1, 20) == -15);
  CHECK(((app_settings_t *)0x0800FC08UL)->chip.iset == 45 && ((app_settings_t *)0x0800FC08UL)->capacity_mah == 12300);
  /* never over Wi-Fi: cells, voltage; nonsense and broken lines */
  s = g_app.s;
  sim_rx("C,SET,1,6"); sim_rx("C,SET,2,170"); sim_rx("C,SET,3,98"); sim_rx("C,SET,3,9"); sim_rx("C,SET,20,0"); sim_rx("C,SET,-1,0"); sim_rx("C,SET,3"); sim_rx("C,SET,3,50,1");
  sim_rx("C,SET,3,"); sim_rx("C,SET,3,99999999999"); sim_rx("C,SET,5,2,"); sim_rx_raw("$C,SET,3,50*00\n$C,SET,3,50\n$$*\n\n$*00\n$C,SET,3,5"); WAIT(500);
  sim_rx_raw("$AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA*00\n"); WAIT(1000);
  s.gauge_remaining_mah = g_app.s.gauge_remaining_mah; s.gauge_capacity_mah = g_app.s.gauge_capacity_mah; s.last_page = g_app.s.last_page;
  CHECK(!memcmp(&s, &g_app.s, sizeof s) && safe());
  /* charging off by the user stays off, also after the chip restarts, and comes back on request */
  sim_rx("C,CHG,0"); WAIT(1500); CHECK(!(sim_reg[0] & 1) && field(0, 14) == 0 && g_app.faults == 0);
  sim_chip_reset(); charge(); WAIT(1500); CHECK(safe() && !(sim_reg[0] & 1)); WAIT(5000); CHECK(!(sim_reg[0] & 1) && g_app.faults == 0);
  sim_rx("C,CHG,1"); WAIT(1500); CHECK((sim_reg[0] & 1) && field(0, 14) == 1);
  /* the chip switched its charger off itself (full): "allowed" again must not start it */
  sim_reg[0] &= 0xFE; sim_reg[0x31] = 0x35; sim_rx("C,CHG,1"); WAIT(1500); CHECK(!(sim_reg[0] & 1) && field(0, 8) == 5); sim_reg[0] |= 1; charge(); WAIT(500);
  /* a setting sent while the chip sleeps gets there when it wakes up */
  sim_asleep = true; WAIT(3000); sim_rx("C,SET,5,6"); WAIT(3000); CHECK(sim_reg[6] != 6 && field(1, 7) == 6); sim_asleep = false; WAIT(3000); CHECK(sim_reg[6] == 6);
  /* S2 wakes the sleeping chip; awake it gets no pulses */
  n = sim_pulses; WAKE(); KEY(KEY_EVENT_S2_CLICK); WAIT(1500); CHECK(sim_pulses == n);
  idle(); sim_asleep = true; WAIT(3000); CHECK(g_app.state == STATE_ASLEEP); WAKE(); sim_wakeable = true; KEY(KEY_EVENT_S2_CLICK); WAIT(1500); CHECK(sim_pulses == n + 1 && !sim_asleep && g_app.state == STATE_STANDBY && safe());
  sim_wakeable = false; charge(); WAIT(2000);
  /* back to what the rest of the script expects */
  sim_rx("C,SET,3,60"); sim_rx("C,SET,4,4"); sim_rx("C,SET,18,0"); WAIT(1500); CHECK(safe() && sim_reg[3] == 60);
}

/* The ESP: on with a charger or a device, off 2 min after, S2 gives 10 min */
static void wifi_test(void)
{
  int n;
  charge(); WAIT(900000); CHECK(sim_esp); sim_rx("N,2,-61,0"); WAIT(500); CHECK(g_app.wifi == 2);
  idle(); WAIT(110000); CHECK(sim_esp); sim_rx("N,2,-61,0"); WAIT(5000); CHECK(g_app.wifi == 2); WAIT(9000); CHECK(!sim_esp && g_app.wifi == 0);
  n = sim_lines[0] + sim_lines[1]; sim_rx("N,2,-61,0"); sim_rx("C,CHG,0"); WAIT(60000); CHECK(sim_lines[0] + sim_lines[1] == n && g_app.wifi == 0 && (sim_reg[0] & 1));
  /* S1, S3, the menu and the press that only lights the screen do not switch it on */
  WAKE(); KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_LONG); KEY(KEY_EVENT_S2_LONG); CHECK(!sim_esp);
  n = sim_lines[1]; KEY(KEY_EVENT_S2_CLICK); WAIT(500); CHECK(sim_esp && sim_lines[1] > n); WAIT(590000); CHECK(sim_esp);
  KEY(KEY_EVENT_S2_CLICK); WAIT(590000); CHECK(sim_esp); WAIT(15000); CHECK(!sim_esp);     /* pressed again: 10 min more */
  /* a phone and a charger bring it back, also from the sleeping chip behind a dark screen */
  discharge(); WAIT(2000); CHECK(sim_esp); idle(); WAIT(125000); CHECK(!sim_esp);
  sim_int = false; sim_asleep = true; WAIT(700000); CHECK(!sim_esp && !sim_light); sim_int = true; sim_asleep = false; charge(); WAIT(2500); CHECK(sim_esp && safe());
  /* a short charge does not cut the 10 min of S2 */
  idle(); WAIT(1000); KEY(KEY_EVENT_S2_CLICK); charge(); WAIT(3000); idle(); WAIT(500000); CHECK(sim_esp); WAIT(110000); CHECK(!sim_esp);
  /* the chip falls asleep with the charger still marked: off after 2 min */
  charge(); WAIT(3000); CHECK(sim_esp); sim_asleep = true; WAIT(130000); CHECK(!sim_esp); sim_asleep = false;
  idle(); WAIT(130000); CHECK(!sim_esp); sim_wakeable = false; charge(); WAIT(2000);
}

/* The fan icon: turns while the fan runs, next to the other marks, and leaves nothing behind */
static void fan_test(void)
{
  static uint16_t before[22][320]; int k, seen = 0, c; uint32_t b; uint8_t on = g_app.s.fan_on_temp_c, off = g_app.s.fan_off_temp_c;
  extern bool sim_fan;
  for (c = 0; c < 4; c++) {        /* Wi-Fi and the PD mark, with and without */
    if (c & 1) charge(); else idle();
    WAKE(); WAIT(1500); g_app.wifi = 0; if (c & 2) sim_rx("N,2,-61,0"); WAIT(1000); CHECK(!sim_fan && g_app.fan == 0 && g_app.wifi == (c & 2)); memcpy(before, sim_fb, sizeof before);
    b = sim_bytes; WAIT(2000); b = sim_bytes - b; k = (int)b; g_app.s.fan_on_temp_c = g_app.s.fan_off_temp_c = 0; WAIT(1000); CHECK(sim_fan && memcmp(before, sim_fb, sizeof before));
    for (k = 0; k < 10; k++) { WAIT(100); seen |= 1 << g_app.fan; }
    CHECK(seen == 0x1E); { char s[24]; snprintf(s, sizeof s, "k-fan%d", c); shot(s); }
    if (c == 3) { b = sim_bytes; WAIT(2000); printf("app: turning fan, %u bytes per second to the panel\n", (sim_bytes - b) / 2); }
    g_app.s.fan_on_temp_c = on; g_app.s.fan_off_temp_c = off; if (c & 2) sim_rx("N,2,-61,0"); WAIT(6000); if (c & 2) sim_rx("N,2,-61,0"); WAIT(6000); WAKE(); if (c & 2) sim_rx("N,2,-61,0"); WAIT(1000);
    CHECK(!sim_fan && g_app.fan == 0 && !memcmp(before, sim_fb, sizeof before));
  }
  for (k = 0; k < 3; k++) { g_app.s.fan_on_temp_c = g_app.s.fan_off_temp_c = 0; WAKE(); WAIT(500); { char s[24]; snprintf(s, sizeof s, "k-fan-page%d", k); shot(s); } KEY(KEY_EVENT_S3_CLICK); }
  /* in the menu it does not repaint anything */
  KEY(KEY_EVENT_S2_LONG); WAIT(500); b = sim_bytes; WAIT(3000); CHECK(sim_bytes == b); KEY(KEY_EVENT_S2_LONG);
  g_app.s.fan_on_temp_c = on; g_app.s.fan_off_temp_c = off; WAIT(14000); CHECK(!sim_fan); charge(); WAIT(2000);
}

static void run(void)
{
  if (getenv("BOOTWAKE")) {
    /* EN is connected (see main): awake and with real values already in the first picture */
    CHECK(sim_pulses == 1 && !sim_asleep && g_app.known && g_app.state == STATE_STANDBY && safe() && sim_ms < 2000); shot("8-boot-wake");
    printf("app: first picture after %u ms, pulses %d, asleep %d, known %d, state %d, safe %d, err %d\n", sim_ms, sim_pulses, sim_asleep, g_app.known, g_app.state, safe(), g_app.chip_err); WAIT(8000); CHECK(sim_pulses == 1 && g_app.state == STATE_STANDBY);
    WAIT(580000); CHECK(sim_esp); WAIT(20000); CHECK(!sim_esp);     /* 10 min after a start */
    printf(bad ? "%d checks failed\n" : "app: wake at power-up passed\n", bad); exit(bad != 0);
  }
  /* chip silent after a battery cut: home with dashes, nothing made up */
  WAIT(1500); CHECK(sim_esp);
  CHECK(sim_light && g_app.screen == SCREEN_HOME && !g_app.known && g_app.state == STATE_ASLEEP);
  shot(name("8-asleep", 0)); g_app.s.language = 1; WAIT(1000); shot(name("8-asleep", 1)); g_app.s.language = 0; WAIT(1000);
  KEY(KEY_EVENT_S3_CLICK); CHECK(g_app.screen == SCREEN_DETAILS); shot("8-asleep-details"); KEY(KEY_EVENT_S1_CLICK); CHECK(g_app.screen == SCREEN_HOME);
  /* one try by itself after power-up, then only when S2 is pressed */
  CHECK(sim_pulses == 1); WAIT(8000); CHECK(sim_pulses == 1); KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S2_CLICK); WAIT(3000); CHECK(sim_pulses == 2 && g_app.screen == SCREEN_HOME);
  /* About must not say OK before the chip has answered */
  KEY(KEY_EVENT_S2_LONG); for (i = 0; i < 25; i++) KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S2_CLICK); shot("f-about-no-chip"); { int x, y, green = 0; for (y = 83; y < 109; y++) for (x = 200; x < 310; x++) green += sim_fb[y][x] == __builtin_bswap16(0x5F2F) || sim_fb[y][x] == 0x5F2F; CHECK(green == 0); }
  KEY(KEY_EVENT_S2_CLICK); for (i = 0; i < 25; i++) KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_LONG);
  sim_asleep = false; charge(); sim_unsafe_ms = 0;
  WAIT(1000);
  CHECK(safe()); printf("app: unsafe charging after wake %u ms\n", sim_unsafe_ms); CHECK(sim_unsafe_ms < 500);

  for (uk = 0; uk < 2; uk++) {
    if (uk) { KEY(KEY_EVENT_S2_LONG); for (i = 0; i < 25; i++) KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S2_LONG); }
    charge(); WAIT(uk ? 300000 : 1200000); WAKE();
    shot(name("1-home-charge", uk));
    KEY(KEY_EVENT_S3_CLICK); shot(name("4-details", uk));
    KEY(KEY_EVENT_S3_CLICK); shot(name("5-graph", uk));
    KEY(KEY_EVENT_S3_CLICK);
    sim_reg[0x31] = 0x35; WAIT(2000); shot(name("3-home-full", uk));
    idle(); WAIT(2000); shot(name("9-standby", uk));
    discharge(); WAIT(180000); WAKE(); shot(name("2-home-discharge", uk));
    KEY(KEY_EVENT_S2_LONG);
    for (i = 0; i < 22; i++) {
      if (i == 2 || i % 5 == 2 || i == 21) { char b[24]; snprintf(b, sizeof b, "6-menu%02d", i); shot(name(b, uk)); }
      KEY(KEY_EVENT_S2_CLICK);
      if (i == 2) shot(name("6-menu-edit", uk));
      if (i == 20) { shot(name("a-reset", uk)); }
      if (i == 21) { shot(name("b-about", uk)); }
      /* walk through every value of the row: catches missing characters and texts that do not fit */
      if (i < 20) { int k; for (k = 0; k < 250; k++) { sim_key = KEY_EVENT_S1_CLICK; WAIT(1); }
        for (k = 0; k < 250; k++) { sim_key = KEY_EVENT_S3_CLICK; WAIT(1); }
        /* long S2 drops the value and goes home; the menu keeps its place */
        KEY(KEY_EVENT_S2_LONG); CHECK(g_app.screen == SCREEN_HOME && !g_app.editing && g_app.menu_index == i); KEY(KEY_EVENT_S2_LONG); CHECK(g_app.screen == SCREEN_MENU); }
      else KEY(KEY_EVENT_S2_CLICK);
      KEY(KEY_EVENT_S3_CLICK);
    }
    CHECK(safe());
    KEY(KEY_EVENT_S2_LONG);
    /* faults */
    { static const uint8_t r[] = {0x38, 0x38, 0x33, 0x31}, v[] = {0x10, 0x20, 0x40, 0x06};
      for (i = 0; i < 4; i++) { discharge(); sim_reg[r[i]] |= v[i]; if (i == 3) sim_reg[0x31] = 6; WAIT(1500);
        { char b[24]; snprintf(b, sizeof b, "7-fault%d", i); shot(name(b, uk)); } KEY(KEY_EVENT_S2_CLICK); sim_reg[0x33] = 0; discharge(); WAIT(1500); if (i < 2) CHECK(!(sim_reg[0x38] & v[i])); } }
    /* the chip restarts and refuses the voltage */
    charge(); sim_chip_reset(); charge(); sim_stuck = 2; WAIT(1500);
    CHECK(!(sim_reg[0] & 1)); shot(name("7-fault-settings", uk));
    KEY(KEY_EVENT_S3_CLICK); WAIT(1000); shot(name("c-blocked", uk));
    sim_stuck = -1; WAIT(4000); CHECK(safe() && (sim_reg[0] & 1));
    charge(); WAIT(1000);
  }
  /* save, change a value and store it */
  KEY(KEY_EVENT_S2_LONG); for (i = 0; i < 25; i++) KEY(KEY_EVENT_S1_CLICK); for (i = 0; i < 3; i++) KEY(KEY_EVENT_S3_CLICK);
  KEY(KEY_EVENT_S2_CLICK); for (i = 0; i < 37; i++) KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S2_CLICK);
  CHECK(sim_reg[3] == 60 && ((app_settings_t *)0x0800FC08UL)->chip.iset == 60);
  /* a soft setting that does not stick is reported in its row */
  KEY(KEY_EVENT_S3_CLICK); sim_stuck = 0x0C; KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S2_CLICK); WAIT(1000); shot("d-not-written-uk"); sim_stuck = -1;
  KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_CLICK); WAIT(500); CHECK((sim_reg[0x0C] >> 5) == 4);

  /* holding a button while editing goes the same way as pressing it */
  { int16_t was; KEY(KEY_EVENT_S2_CLICK); was = g_app.edit_value; sim_down[2] = true; WAIT(1000); sim_down[2] = false; CHECK(g_app.edit_value < was);
    was = g_app.edit_value; sim_down[0] = true; WAIT(1000); sim_down[0] = false; CHECK(g_app.edit_value > was); }
  /* nobody presses anything: home after 10 s, the unsaved value is dropped */
  WAIT(8500); CHECK(g_app.screen == SCREEN_MENU && g_app.editing); WAIT(2500); CHECK(g_app.screen == SCREEN_HOME && !g_app.editing && g_app.s.chip.power == 4);
  KEY(KEY_EVENT_S2_LONG); for (i = 0; i < 25; i++) KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S2_CLICK); CHECK(g_app.screen == SCREEN_ABOUT); WAIT(11000); CHECK(g_app.screen == SCREEN_HOME);
  KEY(KEY_EVENT_S2_LONG); KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_CLICK); CHECK(g_app.screen == SCREEN_RESET); WAIT(11000); CHECK(g_app.screen == SCREEN_HOME && g_app.s.language == 1);

  /* capacity: 0.1 Ah a press, faster when held, stops at the limits */
  { int16_t was; KEY(KEY_EVENT_S2_LONG); for (i = 0; i < 25; i++) KEY(KEY_EVENT_S1_CLICK); for (i = 0; i < MENU_CAPACITY; i++) KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S2_CLICK);
    was = g_app.edit_value; KEY(KEY_EVENT_S1_CLICK); CHECK(g_app.edit_value == was + 1); shot("h-capacity");
    sim_down[0] = true; WAIT(6000); sim_down[0] = false; CHECK(g_app.edit_value > was + 400); sim_down[0] = true; WAIT(30000); sim_down[0] = false; CHECK(g_app.edit_value == 2500); shot("h-capacity-max");
    sim_down[2] = true; WAIT(30000); sim_down[2] = false; CHECK(g_app.edit_value == 10); KEY(KEY_EVENT_S2_LONG); CHECK(menu_get(&g_app.s, MENU_CAPACITY) == was); }

  link_test(); wifi_test(); fan_test();
  WAKE(); KEY(KEY_EVENT_S2_LONG);
  /* the screen goes off while charging, although it was left in the menu */
  CHECK(sim_light); WAIT(31000); CHECK(!sim_light);
  sim_chip_reset(); charge(); sim_unsafe_ms = 0; WAIT(3000); CHECK(safe() && !sim_light); printf("app: dark screen, unsafe charging %u ms\n", sim_unsafe_ms); CHECK(sim_unsafe_ms < 1500);
  sim_down[2] = true; WAIT(500); sim_down[2] = false; sim_key = KEY_EVENT_S3_CLICK; WAIT(700); CHECK(sim_light); shot("e-after-wake-uk");
  /* off on standby, back when a charger comes; chip asleep then */
  idle(); WAIT(32000); CHECK(!sim_light); sim_int = false; sim_asleep = true; WAIT(100000); CHECK(!sim_light);
  sim_int = true; sim_asleep = false; sim_chip_reset(); charge(); WAIT(2500); CHECK(sim_light && safe());
  /* the light comes on with the finished picture: new values, no repaint in front of the user, also after leaving the menu */
  for (i = 0; i < 2; i++) {
    idle(); WAIT(1000); WAKE(); if (i) KEY(KEY_EVENT_S2_LONG); WAIT(32000); CHECK(!sim_light && g_app.screen == SCREEN_HOME);
    measures(12810 - 100 * i, 0, 0, 0); t0 = sim_ms; sim_down[1] = true; while (!sim_light && sim_ms - t0 < 3000) WAIT(1);
    printf("app: light %u ms after the press\n", sim_ms - t0); CHECK(sim_light && sim_ms - t0 < 300);
    WAIT(50); sim_down[1] = false; WAIT(1500); CHECK(!memcmp(sim_lit, sim_fb, sizeof sim_fb) && g_app.m.vbat_mv == 12810 - 100 * i);
  }
  charge(); WAIT(2000);
  /* a phone lights the screen like a charger does, once; then the screen goes off again */
  idle(); WAIT(33000); CHECK(!sim_light); discharge(); WAIT(1500); CHECK(sim_light && g_app.state == STATE_DISCHARGING); WAIT(31000); CHECK(!sim_light); WAIT(20000); CHECK(!sim_light);
  /* a charger on a full battery must not keep the screen on */
  idle(); WAIT(3000); sim_reg[0x31] = 0x35; sim_reg[0x33] = 0x86; sim_reg[0x34] = 0x90; measures(13900, 0, 20050, 0); WAIT(2500); CHECK(sim_light && g_app.state == STATE_CHARGED); WAIT(32000); CHECK(!sim_light);
  /* output locked: a device but no voltage. Not a discharge; S2 gives one pulse; gone when the voltage comes */
  idle(); WAIT(3000); discharge(); measures(13580, 7, 0, 0); { int n; for (i = 0; i < 30; i++) { WAIT(100); CHECK(g_app.state != STATE_DISCHARGING); } CHECK(sim_light && g_app.state == STATE_NO_OUTPUT && field(0, 9) == 0);
    shot("i-output-off-uk"); g_app.s.language = 0; WAIT(1000); shot("i-output-off-en"); g_app.s.language = 1; WAIT(1000);
    n = sim_pulses; KEY(KEY_EVENT_S2_CLICK); WAIT(1500); CHECK(sim_pulses == n + 1); }
  discharge(); WAIT(1500); CHECK(g_app.state == STATE_DISCHARGING && field(0, 9) == 2);
  charge(); WAIT(35000);
  /* times carry units; the longest ones still fit (the panel reports texts that do not) */
  { uint32_t ms = g_app.session_ms, ah = g_app.session_mah; int k;
    for (k = 0; k < 2; k++) {
      g_app.s.language = (uint8_t)k; idle(); WAKE(); WAIT(1000); g_app.session_ms = 45U * 60000U; g_app.session_mah = 1230U; WAIT(1000); shot(name("j-time-short", k));
      g_app.session_ms = (99U * 60U + 59U) * 60000U; g_app.session_mah = 249900U; WAIT(1000); shot(name("j-time-long", k));
      KEY(KEY_EVENT_S3_CLICK); WAIT(500); shot(name("j-time-tile", k)); KEY(KEY_EVENT_S1_CLICK);
      discharge(); WAIT(4000); g_app.minutes_left = 498U; shot(name("j-left", k)); }
    g_app.s.language = 1; g_app.session_ms = ms; g_app.session_mah = ah; charge(); WAIT(35000); }
  /* off, then a fault */
  WAIT(32000); CHECK(!sim_light); sim_reg[0x33] |= 0x40; WAIT(4000); CHECK(sim_light); sim_reg[0x33] &= 0xBF; WAIT(1000);
  /* full for ten minutes and idle for ten: the flash is not worn */
  sim_reg[0x31] = 0x35; WAIT(120000); erases = sim_erases; WAIT(600000); CHECK(sim_erases - erases <= 1);
  /* repaint cost */
  t0 = sim_bytes; WAIT(10000); printf("app: %u bytes per second to the panel at rest\n", (sim_bytes - (uint32_t)t0) / 10);
  printf(bad ? "%d checks failed\n" : "app: all checks passed\n", bad);
  exit(bad != 0);
}

void sim_step(void)
{
  static char stack[262144];
  if (sim_ms < until) return;
  if (!script.uc_stack.ss_sp) { getcontext(&script); script.uc_stack.ss_sp = stack; script.uc_stack.ss_size = sizeof stack; makecontext(&script, run, 0); }
  swapcontext(&prog, &script);
}

int main(void)
{
  sim_flash_init(); sim_chip_reset(); sim_asleep = true;
  if (getenv("BOOTWAKE")) { sim_wakeable = true; idle(); }
  return app_main();
}