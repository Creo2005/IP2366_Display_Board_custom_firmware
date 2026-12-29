/* Runs the whole program against the simulated chip and panel; saves screenshots as .ppm to $SHOTS. */
#include "sim.h"
#include "app.h"
#include "journal.h"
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

static void TWICE(void) { KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S2_CLICK); }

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
static log_t rec(int back);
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
  sim_rx("N,1,-61,0"); WAIT(500); CHECK(g_app.wifi == 1); sim_rx("N,0,0,0"); WAIT(500); CHECK(g_app.wifi == 1); WAIT(13000); CHECK(g_app.wifi == 0);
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
  /* "never" from Home Assistant lights a dark screen and keeps it on, a time switches it off again */
  { char s[32]; uint8_t was = g_app.s.screen_off;
    snprintf(s, sizeof s, "C,SET,%d,1", MENU_SCREEN_OFF); sim_rx(s); WAIT(8000); CHECK(!sim_light);
    snprintf(s, sizeof s, "C,SET,%d,0", MENU_SCREEN_OFF); sim_rx(s); WAIT(700); CHECK(sim_light); WAIT(400000); CHECK(sim_light);
    snprintf(s, sizeof s, "C,SET,%d,2", MENU_SCREEN_OFF); sim_rx(s); WAIT(12000); CHECK(!sim_light);
    snprintf(s, sizeof s, "C,SET,%d,%d", MENU_SCREEN_OFF, was); sim_rx(s); WAIT(1500); CHECK(g_app.s.screen_off == was && !sim_light); }
  /* back to what the rest of the script expects */
  sim_rx("C,SET,3,60"); sim_rx("C,SET,4,4"); sim_rx("C,SET,18,0"); WAIT(1500); CHECK(safe() && sim_reg[3] == 60);
}

/* The ESP: on with a charger or a device, off 2 min after; S2 twice switches it on for 10 min, or off */
static void wifi_test(void)
{
  int n;
  charge(); WAIT(900000); CHECK(sim_esp); sim_rx("N,2,-61,0"); WAIT(500); CHECK(g_app.wifi == 2);
  idle(); WAIT(110000); CHECK(sim_esp); sim_rx("N,2,-61,0"); WAIT(5000); CHECK(g_app.wifi == 2); WAIT(9000); CHECK(!sim_esp && g_app.wifi == 0);
  n = sim_lines[0] + sim_lines[1]; sim_rx("N,2,-61,0"); sim_rx("C,CHG,0"); WAIT(60000); CHECK(sim_lines[0] + sim_lines[1] == n && g_app.wifi == 0 && (sim_reg[0] & 1));
  /* a press on the dark screen only lights it, with any button; single presses and the menu do nothing either */
  for (n = 0; n < 3; n++) { WAIT(35000); CHECK(!sim_light); sim_down[n] = true; WAIT(50); sim_down[n] = false; WAIT(1200); CHECK(sim_light && !sim_esp && g_app.screen == SCREEN_HOME); }
  g_app.s.screen_off = 0; KEY(KEY_EVENT_S2_CLICK); WAIT(600); KEY(KEY_EVENT_S2_CLICK); WAIT(600); CHECK(!sim_esp && g_app.wifi == 0);
  KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_CLICK); WAIT(600); CHECK(!sim_esp);
  KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_LONG); KEY(KEY_EVENT_S2_LONG); CHECK(!sim_esp);
  n = sim_lines[1]; TWICE(); CHECK(sim_esp && g_app.wifi == 1); WAIT(500); CHECK(sim_lines[1] > n); WAIT(590000); CHECK(sim_esp); WAIT(15000); CHECK(!sim_esp);
  TWICE(); CHECK(sim_esp); sim_rx("N,2,-61,0"); WAIT(500); CHECK(g_app.wifi == 2); TWICE(); CHECK(!sim_esp && g_app.wifi == 0); WAIT(60000); CHECK(!sim_esp);
  /* off by hand while charging: stays off, twice again or the next connection brings it back */
  charge(); WAIT(3000); CHECK(sim_esp); TWICE(); CHECK(!sim_esp); WAIT(900000); CHECK(!sim_esp && g_app.state == STATE_CHARGING);
  TWICE(); CHECK(sim_esp); WAIT(900000); CHECK(sim_esp); TWICE(); CHECK(!sim_esp); idle(); WAIT(5000); CHECK(!sim_esp); charge(); WAIT(3000); CHECK(sim_esp);
  TWICE(); idle(); WAIT(130000); CHECK(!sim_esp); g_app.s.screen_off = 3;
  /* a phone and a charger bring it back, also from the sleeping chip behind a dark screen */
  discharge(); WAIT(2000); CHECK(sim_esp); idle(); WAIT(125000); CHECK(!sim_esp);
  sim_int = false; sim_asleep = true; WAIT(700000); CHECK(!sim_esp && !sim_light); sim_int = true; sim_asleep = false; charge(); WAIT(2500); CHECK(sim_esp && safe());
  /* a short charge does not cut the 10 min of S2 */
  idle(); WAIT(130000); CHECK(!sim_esp); TWICE(); charge(); WAIT(3000); idle(); WAIT(500000); CHECK(sim_esp); WAIT(110000); CHECK(!sim_esp);
  /* the chip falls asleep with the charger still marked: off after 2 min */
  charge(); WAIT(3000); CHECK(sim_esp); sim_asleep = true; WAIT(130000); CHECK(!sim_esp); sim_asleep = false;
  idle(); WAIT(130000); CHECK(!sim_esp); sim_wakeable = false; charge(); WAIT(2000);
}

/* A charger with a USB-A socket: the chip charges, but does not mark a USB-C charger in 0x34 */
static void usb_a(int phase, int v) { sim_reg[0x31] = (uint8_t)(0x20 | phase); sim_reg[0x33] = 0x81; sim_reg[0x34] = 0; measures(13470, 635, v, 1900); }
static void charger_test(void)
{
  uint32_t n, mah; int k; char s[24];
  idle(); WAIT(130000); n = store_log_count(); mah = g_app.session_mah; CHECK(!sim_esp || g_app.s.wifi == 0);
  usb_a(2, 4712); WAIT(5000); CHECK(g_app.state == STATE_CHARGING && field(0, 9) == 1 && sim_esp); (void)mah;
  WAIT(3600000); CHECK(sim_esp && g_app.state == STATE_CHARGING && g_app.session_mah > 620 && g_app.session_mah < 650);      /* an hour: far more than the 10 min */
  usb_a(2, 8596); sim_reg[0x34] = 0x08; WAIT(900000); CHECK(sim_esp && g_app.state == STATE_CHARGING && field(0, 13) == 2);   /* QC */
  /* full with that charger: "charged", rests, the ESP stays on */
  sim_reg[0x31] = 0x35; measures(14600, 0, 5050, 0); WAIT(5000); CHECK(g_app.state == STATE_CHARGED && g_app.percent == 100 && (sim_reg[8] >> 2 & 3) == 0); WAIT(1200000); CHECK(sim_esp && g_app.state == STATE_CHARGED);
  CHECK(store_log_count() == n + 1); { log_t l = rec(0); CHECK(l.type == LOG_CHARGE && l.why == END_FULL); }
  /* charging not allowed: the charger is still there */
  sim_reg[0x31] = 0; measures(13400, 0, 5050, 0); WAIT(900000); CHECK(sim_esp && g_app.state == STATE_CONNECTED);
  /* the full mark stays behind after unplugging: the voltage is gone, so no charger */
  sim_reg[0x31] = 0x35; measures(13400, 0, 300, 0); WAIT(130000); CHECK(!sim_esp && g_app.state == STATE_STANDBY); idle(); WAIT(5000);
  /* our own output is not a charger, neither with a device nor just after it: the voltage falls slowly */
  discharge(); WAIT(20000); CHECK(g_app.state == STATE_DISCHARGING); sim_reg[0x34] = 0; for (k = 0; k < 30; k++) { WAIT(100); CHECK(g_app.state != STATE_CHARGING && g_app.state != STATE_CONNECTED); }
  sim_reg[0x31] = 0; measures(13300, 0, 10926, 0); WAIT(700); CHECK(g_app.state == STATE_STANDBY); measures(13300, 0, 2000, 0); WAIT(2000); CHECK(g_app.state == STATE_STANDBY); idle(); WAIT(5000);
  /* the row of the menu: on, off, auto; not over Wi-Fi */
  WAIT(130000); CHECK(!sim_esp); k = g_app.s.screen_off; g_app.s.screen_off = 0; WAKE(); WAIT(610000); CHECK(!sim_esp);
  KEY(KEY_EVENT_S2_LONG); for (i = 0; i < 25; i++) { KEY(KEY_EVENT_S1_CLICK); } for (i = 0; i < MENU_WIFI; i++) { KEY(KEY_EVENT_S3_CLICK); }
  for (i = 0; i < 2; i++) { snprintf(s, sizeof s, "q-wifi-auto%d", i); g_app.s.language = (uint8_t)i; WAIT(400); shot(s); }
  KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_CLICK); WAIT(500); CHECK(g_app.s.wifi == 1 && sim_esp && ((app_settings_t *)0x0800FC08UL)->wifi == 1); shot("q-wifi-on");
  WAIT(3600000); CHECK(sim_esp && g_app.screen == SCREEN_HOME); sim_asleep = true; WAIT(900000); CHECK(sim_esp); sim_asleep = false; WAIT(2000);
  KEY(KEY_EVENT_S2_LONG); KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_CLICK); WAIT(500); CHECK(g_app.s.wifi == 2 && !sim_esp && g_app.wifi == 0); shot("q-wifi-off");
  KEY(KEY_EVENT_S2_LONG); KEY(KEY_EVENT_S2_CLICK); charge(); WAIT(5000); CHECK(!sim_esp && g_app.state == STATE_CHARGING);
  TWICE(); CHECK(sim_esp); WAIT(610000); CHECK(!sim_esp); TWICE(); CHECK(sim_esp); TWICE(); CHECK(!sim_esp);      /* off in the menu: only by hand, 10 min */
  KEY(KEY_EVENT_S2_LONG); KEY(KEY_EVENT_S2_CLICK); KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S2_CLICK); WAIT(500); CHECK(g_app.s.wifi == 0 && sim_esp);
  KEY(KEY_EVENT_S2_LONG); snprintf(s, sizeof s, "C,SET,%d,2", MENU_WIFI); sim_rx(s); WAIT(500); CHECK(g_app.s.wifi == 0);
  g_app.s.screen_off = (uint8_t)k; charge(); WAIT(2000);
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

/* The coil disturbs the thermistor: the fan and the shown temperature do not follow it, but follow real heat */
static void noise_test(void)
{
  int k, n, ons = 0, wrong[3] = {0};
  charge(); WAKE(); WAIT(3000);
  for (n = 1; n <= 2; n++) { sim_noise = n; for (k = 0; k < 6000; k++) { if (k % 200 == 0) WAKE(); WAIT(100); ons += sim_fan; wrong[n] += g_app.m.ntc_temp_c10 < 290 || g_app.m.ntc_temp_c10 > 310; } }
  printf("app: noisy thermistor, fan on %d, wrong temperature %d and %d of 6000\n", ons, wrong[1], wrong[2]); CHECK(!ons && !wrong[1] && wrong[2] < 60);
  sim_adc = 700; WAIT(5000); CHECK(sim_fan && g_app.m.ntc_temp_c10 > 600);
  sim_adc = 1825; WAIT(16000); CHECK(!sim_fan); sim_noise = 0; WAIT(3000);
}

/* The history in the external memory */
#define TIME0 1798234200U      /* 25.12.2026 21:30 */
static log_t rec(int back) { log_t l; memset(&l, 0, sizeof l); if (!store_log_read((uint32_t)back, &l)) { bad++; printf("FAIL record %d\n", back); } return l; }
static void log_test(void)
{
  uint32_t n, tr; log_t l; health_t h, h0; trace_t t; int k; uint8_t cap = g_app.s.percent_by_voltage;
  idle(); WAIT(5000); n = store_log_count(); CHECK(store_state() == STORE_READY && n > 0); CHECK(cap == 0);
  sim_rx("N,2,-61,1798234200"); WAIT(500);
  /* a charge of 20 min, 5.87 A, 13.42 V, unplugged */
  journal_health(&g_app, &h0); charge(); WAIT(1200000); idle(); WAIT(5000);
  CHECK(store_log_count() == n + 1); l = rec(0);
  printf("app: charge %u s, %u mAh, %u mWh, max %u, %u-%u %%, %u measurements, at %u\n", l.seconds, l.mah, l.mwh, l.max_w10, l.percent_from, l.percent_to, l.trace_count, l.time);
  CHECK(l.type == LOG_CHARGE && l.why == END_UNPLUGGED && l.seconds >= 1198 && l.seconds <= 1201 && l.mah >= 1950 && l.mah <= 1960 && l.mwh >= 26100 && l.mwh <= 26300 && l.max_w10 == 787 && l.t_board == 29);
  CHECK(l.trace_count >= 598 && l.trace_count <= 602 && l.time >= TIME0 && l.time <= TIME0 + 2 && l.vbat_mv == 13420 && l.ibat_ma == 5870);
  CHECK(store_trace_read(l.trace_first, &t) && t.vbat_mv == 13420 && t.ibat_ma == 5870 && t.vbus_mv == 20050 && t.ibus_ma == 4120 && t.t_board == 29 && t.t_battery == 24);
  /* a discharge; a charger that drops the voltage for a moment does not cut a charge in two */
  discharge(); WAIT(600000); idle(); WAIT(4500); l = rec(0); CHECK(store_log_count() == n + 2 && l.type == LOG_DISCHARGE && l.ibat_ma == -3100 && l.mah >= 514 && l.mah <= 518 && l.why == END_UNPLUGGED);
  journal_health(&g_app, &h); CHECK(l.total_out_mah >= 516 && h.cycles10 >= h0.cycles10);
  charge(); WAIT(120000); idle(); WAIT(1500); charge(); WAIT(120000); CHECK(store_log_count() == n + 2);
  /* straight from charging to discharging, then nothing worth writing */
  discharge(); WAIT(120000); CHECK(store_log_count() == n + 3); l = rec(0); CHECK(l.type == LOG_CHARGE && l.seconds >= 237 && l.seconds <= 242); idle(); WAIT(4500); CHECK(store_log_count() == n + 4);
  measures(13400, 20, 5000, 20); sim_reg[0x31] = 8; sim_reg[0x34] = 0x60; WAIT(20000); idle(); WAIT(5000); CHECK(store_log_count() == n + 4);
  /* a short circuit: a record of its own with the minutes before it, not repeated every second */
  discharge(); WAIT(400000); sim_reg[0x38] |= 0x10; WAIT(1500); CHECK(store_log_count() == n + 5); l = rec(0);
  CHECK(l.type == LOG_FAULT && l.why == FAULT_SHORT && l.trace_count == 150 && l.vbat_mv == 12960 && l.ibat_ma == -3100 && l.vbus_mv == 15010 && l.percent_to == g_app.percent);
  CHECK(store_trace_read(l.trace_first + 149, &t) && (t.state & 0x80) && t.ibat_ma == -3100 && store_trace_read(l.trace_first, &t) && !(t.state & 0x80));
  for (k = 0; k < 5; k++) { KEY(KEY_EVENT_S2_CLICK); WAIT(1500); sim_reg[0x38] |= 0x10; WAIT(1500); } CHECK(store_log_count() == n + 5);
  sim_reg[0x38] = 0; idle(); WAIT(5000); KEY(KEY_EVENT_S3_CLICK); CHECK(store_log_count() == n + 6); l = rec(0); CHECK(l.type == LOG_DISCHARGE && l.why == END_FAULT);
  /* from empty to full, with a break on the way: the capacity is not learned from a charge */
  g_app.s.capacity_mah = 12000; sim_rx("C,SET,12,121"); sim_rx("C,SET,12,120"); WAIT(1000);
  discharge(); measures(11100, 3000, 15000, 2000); WAIT(130000); idle(); WAIT(5000); l = rec(0); CHECK(l.why == END_EMPTY && g_app.percent == 0);
  charge(); measures(13400, 6000, 20000, 4500); WAIT(3600000); discharge(); measures(13000, 3000, 15000, 2000); WAIT(1200000); charge(); measures(13400, 6000, 20000, 4500); WAIT(4100000);
  sim_reg[0x31] = 0x35; measures(14600, 0, 20000, 0); WAIT(3000); l = rec(0); journal_health(&g_app, &h);
  printf("app: real capacity %u mAh, %u.%u cycles, runs %u\n", h.measured_mah, h.cycles10 / 10, h.cycles10 % 10, l.measured_runs);
  CHECK(l.why == END_FULL && l.type == LOG_CHARGE && h.measured_mah == 0 && l.measured_runs == 0 && g_app.percent == 100);
  idle(); WAIT(5000);
  /* looking at it */
  for (k = 0; k < 2; k++) {
    g_app.s.language = (uint8_t)k; while (g_app.screen != SCREEN_HISTORY) KEY(KEY_EVENT_S3_CLICK); WAIT(1000); shot(name("m-history", k));
    { bool on = sim_esp; TWICE(); WAIT(600); CHECK(g_app.screen == SCREEN_HISTORY && sim_esp != on); TWICE(); WAIT(600); CHECK(g_app.screen == SCREEN_HISTORY && sim_esp == on); }
    KEY(KEY_EVENT_S2_CLICK); WAIT(400); CHECK(g_app.screen == SCREEN_LOG); shot(name("n-log", k)); KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S3_CLICK); KEY(KEY_EVENT_S3_CLICK); shot(name("n-log-down", k)); CHECK(g_app.log_index == 4);
    KEY(KEY_EVENT_S1_CLICK); KEY(KEY_EVENT_S2_CLICK); CHECK(g_app.screen == SCREEN_RECORD); shot(name("o-discharge", k));
    while (g_app.record.type != LOG_FAULT) KEY(KEY_EVENT_S3_CLICK); shot(name("o-fault", k));
    while (g_app.log_index) { KEY(KEY_EVENT_S1_CLICK); } shot(name("o-charge", k)); KEY(KEY_EVENT_S1_CLICK); CHECK(g_app.log_index == 0 && g_app.screen == SCREEN_RECORD);
    { log_t keep = g_app.record; g_app.record.seconds = 359940; g_app.record.mah = 249900; g_app.record.mwh = 5500000; g_app.record.percent_from = g_app.record.percent_to = 100; g_app.record.max_w10 = 1400; g_app.record.seq ^= 1; WAIT(1000); shot(name("o-widest", k)); g_app.record = keep; }
    KEY(KEY_EVENT_S2_CLICK); CHECK(g_app.screen == SCREEN_LOG); sim_down[2] = true; WAIT(8000); sim_down[2] = false; CHECK(g_app.log_index == store_log_count() - 1); shot(name("n-log-end", k));
    WAIT(300); KEY(KEY_EVENT_S2_LONG); CHECK(g_app.screen == SCREEN_HOME);
  }
  while (g_app.screen != SCREEN_HISTORY) KEY(KEY_EVENT_S3_CLICK);
  KEY(KEY_EVENT_S2_CLICK); WAIT(400); KEY(KEY_EVENT_S2_CLICK); g_app.s.screen_off = 0; WAIT(58000); CHECK(g_app.screen == SCREEN_RECORD); WAIT(4000); CHECK(g_app.screen == SCREEN_HOME); g_app.s.screen_off = 3;
  /* the date */
  { static const uint32_t d[] = {1U, 951782400U + 86399U, 1798761599U, 1798761600U, 1835395200U, 2147483647U}; int m; for (m = 0; m < 6; m++) { char s[24]; g_app.record = rec(0); g_app.record.time = d[m]; g_app.screen = SCREEN_RECORD; screens_reset(); WAKE(); WAIT(600); snprintf(s, sizeof s, "p-date%d", m); shot(s); } g_app.screen = SCREEN_HOME; }
  /* from full to empty as recorded on the board: the chip switches the output off at the first touch of the limit, 11.6 V here */
  WAKE(); charge(); sim_reg[0x31] = 0x35; measures(14600, 0, 20000, 0); WAIT(3000); idle(); WAIT(5000); CHECK(g_app.percent == 100);
  discharge(); measures(12700, 6000, 20120, 3500); WAIT(3600000); measures(11900, 6000, 20120, 3500); WAIT(2000); idle(); WAIT(5000);
  l = rec(0); CHECK(l.why == END_UNPLUGGED && l.type == LOG_DISCHARGE && g_app.percent > 40 && g_app.percent < 60);     /* unplugged above the limit */
  n = store_log_count(); discharge(); measures(12600, 6000, 20120, 3500); WAIT(3300000); measures(11628, 3577, 20120, 1950); WAIT(1000);
  measures(12090, 2, 10926, 0); WAIT(400); measures(12134, 0, 4080, 0); WAIT(1000); measures(12429, 0, 0, 0); WAIT(5000);
  CHECK(store_log_count() == n + 1); idle(); WAIT(5000); CHECK(store_log_count() == n + 1);     /* written with the load still plugged in, once */
  l = rec(0); journal_health(&g_app, &h); printf("app: cut off by the chip: %u %%, why %u, real capacity %u mAh\n", g_app.percent, l.why, h.measured_mah);
  CHECK(g_app.percent == 0 && l.why == END_EMPTY && l.percent_to == 0 && h.measured_mah > 11400 && h.measured_mah < 11600 && l.measured_runs == 1);
  /* a charge takes more than the battery gives: 99 % until the chip says full, the capacity stays */
  charge(); measures(13400, 6000, 20000, 4500); WAIT(3450000); CHECK(g_app.percent >= 49 && g_app.percent <= 51); WAIT(4150000); CHECK(g_app.percent == 99);
  sim_reg[0x31] = 0x35; measures(14600, 0, 20000, 0); WAIT(3000); CHECK(g_app.percent == 100); n = h.measured_mah; journal_health(&g_app, &h); CHECK(h.measured_mah == n);
  charge(); measures(13500, 1000, 20000, 1000); WAIT(20000); CHECK(g_app.percent == 100); idle(); WAIT(5000); CHECK(g_app.percent == 100);
  /* idle: nothing is written */
  n = store_log_count(); tr = store_trace_next(); k = sim_nor_erases; WAIT(3600000); CHECK(store_log_count() == n && store_trace_next() == tr && sim_nor_erases == k);
  printf("app: %u records, %u measurements, %d sectors erased\n", n, tr, sim_nor_erases);
  { FILE *f = getenv("NOROUT") ? fopen(getenv("NOROUT"), "wb") : NULL; if (f) { fwrite(sim_nor, 1, 0x1000000, f); fclose(f); } }
  g_app.s.language = 1; charge(); WAIT(2000);
}

/* A restart with the memory of the run before, untouched and then damaged in different ways */
static void restart_test(void)
{
  extern void store_test_reset(void);
  uint32_t n = store_log_count(), tr = store_trace_next(), k; log_t a = rec(0), b; health_t h, g2; trace_t t; static uint8_t copy[0x1000000];
  journal_health(&g_app, &h); CHECK(n > 5 && tr > 3000 && h.measured_mah == a.measured_mah && h.measured_mah > 11000 && a.total_out_mah > 0);
  CHECK(store_trace_read(tr - 1, &t) && !store_trace_read(tr, &t)); (void)g2;
  memcpy(copy, sim_nor, sizeof copy);
  /* goes on where it stopped */
  charge(); WAIT(120000); idle(); WAIT(5000); CHECK(store_log_count() == n + 1); b = rec(0); CHECK(b.seq == a.seq + 1 && b.total_in_mah > a.total_in_mah && b.measured_mah == a.measured_mah && b.time == 0);
  /* power lost while the last record was written: it is skipped, the rest stays */
  memcpy(sim_nor, copy, sizeof copy); memset(sim_nor + 4096 + 64 * n, 0x5A, 20); store_test_reset(); { uint8_t id[3] = {0xEF, 0x40, 0x18}; store_init(id); } CHECK(store_state() == STORE_READY && store_log_count() == n + 1 && store_trace_next() == tr); CHECK(!store_log_read(0, &b) && store_log_read(1, &b) && !memcmp(&a, &b, sizeof a));
  CHECK(store_log_add(&b)); CHECK(store_log_read(0, &b) && b.seq == n + 1);
  /* both rings around several times: always the newest ones, a sector is free ahead */
  for (k = 0; k < 10000; k++) { b.mah = k; if (!store_log_add(&b)) { bad++; break; } if (k % 997 == 0) { uint8_t id[3] = {0xEF, 0x40, 0x18}; uint32_t e = b.seq; store_test_reset(); store_init(id); CHECK(store_log_read(0, &b) && b.seq == e && b.mah == k); } }
  CHECK(store_log_count() == 4032 && store_log_read(4031, &b) && b.mah == 10000 - 4032);
  for (k = 0; k < 2100000; k++) { t.vbat_mv = (uint16_t)k; if (!store_trace_add(&t)) { bad++; break; } }
  { uint8_t id[3] = {0xEF, 0x40, 0x18}; uint32_t e = store_trace_next(); store_test_reset(); store_init(id); CHECK(store_trace_next() == e && store_trace_read(e - 1, &t) && t.vbat_mv == (uint16_t)(k - 1) && store_trace_read(e - 980000, &t) && !store_trace_read(e - 1100000, &t)); }
  /* smaller chips */
  for (k = 0x14; k <= 0x17; k++) { uint8_t id[3] = {0xC8, 0x40, (uint8_t)k}; uint32_t i; memset(sim_nor, 0xFF, 0x1000000); memcpy(sim_nor, "IP2366J1", 8); store_test_reset(); store_init(id); for (i = 0; i < 300000; i++) if (!store_trace_add(&t)) break; CHECK(i == 300000 && store_trace_read(299999, &t)); for (i = 1U << k; i < 0x1000000; i++) if (sim_nor[i] != 0xFF) { bad++; printf("FAIL: wrote past a chip of %u\n", 1U << k); break; } }
  printf(bad ? "%d checks failed\n" : "app: restart passed\n", bad); exit(bad != 0);
}

/* A full LiFePO4 battery with the charger left connected. The chip recharges by itself like the real one. */
static int pulses;
static void full(int mv) { sim_reg[0x31] = 0x35; sim_reg[0x33] = 0x86; sim_reg[0x34] = 0x90; measures(mv, 0, 20050, 0); }
static void plugged(uint32_t s, int rest_mv)
{
  int mv = 13800, code; static const int level[] = {0, 50, 100, 200};
  while (s--) {
    code = sim_reg[8] >> 2 & 3;
    if (code && mv < 14600 - 4 * level[code]) { pulses++; charge(); measures(14630, 1500, 20050, 1000); WAIT(8000); s = s > 8 ? s - 8 : 0; mv = 13900; }
    mv = mv > rest_mv ? mv - 5 : rest_mv;
    full(mv); WAIT(1000);
  }
}
#define LEVEL (sim_reg[8] >> 2 & 3)
static void rest_test(void)
{
  uint8_t was = g_app.s.chip.recharge, vset = g_app.s.chip.vset, stop; uint32_t n;
  idle(); WAIT(5000); KEY(KEY_EVENT_S2_CLICK); g_app.s.chip.recharge = 0; sim_rx("C,SET,7,2"); WAIT(1500); CHECK(LEVEL == 3); stop = sim_reg[8] & 0xF3;
  /* two hours full: not one recharge, "charged" stays, nothing in the history; the charger bit is not touched */
  charge(); WAIT(120000); full(14630); WAIT(3000); CHECK(LEVEL == 0 && (sim_reg[8] & 0xF3) == stop && (sim_reg[0] & 1) && g_app.state == STATE_CHARGED); n = store_log_count();
  pulses = 0; plugged(7200, 13360); printf("app: 2 h full with the charger: %d recharges\n", pulses); CHECK(pulses == 0 && LEVEL == 0 && g_app.state == STATE_CHARGED && g_app.percent == 100 && store_log_count() == n);
  /* a setting changed meanwhile does not end it */
  sim_rx("C,SET,7,1"); WAIT(1500); CHECK(LEVEL == 0 && g_app.s.chip.recharge == 1); sim_rx("C,SET,7,2"); WAIT(1500); CHECK(LEVEL == 0 && g_app.s.chip.recharge == 2);
  /* unplugged: as before; plugged in again: charges and rests again */
  idle(); WAIT(5000); CHECK(LEVEL == 3); charge(); WAIT(20000); CHECK(LEVEL == 3); full(14630); WAIT(3000); CHECK(LEVEL == 0);
  /* a device instead of the charger */
  discharge(); WAIT(5000); CHECK(LEVEL == 3); charge(); WAIT(5000); full(14630); WAIT(3000); CHECK(LEVEL == 0);
  /* one bad reading does nothing, a really low battery is charged, once */
  full(13100); WAIT(1000); full(13360); WAIT(3000); CHECK(LEVEL == 0); full(13150); WAIT(6000); CHECK(LEVEL == 3); WAIT(5000); CHECK(LEVEL == 3); pulses = 0; plugged(600, 13360); CHECK(pulses == 1 && LEVEL == 0);
  /* a day: one recharge */
  pulses = 0; plugged(86400 + 1200, 13360); printf("app: 24 h full with the charger: %d recharges\n", pulses); CHECK(pulses == 1 && LEVEL == 0);
  /* unplugged while the chip does not answer: written when it wakes up */
  sim_asleep = true; WAIT(5000); idle(); sim_asleep = false; WAIT(35000); CHECK(LEVEL == 3);
  /* the chip restarts in the middle */
  charge(); WAIT(3000); full(13900); WAIT(3000); CHECK(LEVEL == 0); sim_chip_reset(); full(13900); WAIT(3000); CHECK(safe() && LEVEL == 0); idle(); WAIT(5000); CHECK(LEVEL == 3);
  /* Li-ion: the level of the menu stays */
  g_app.s.chip.vset = 170; charge(); WAIT(3000); full(16700); WAIT(3000); CHECK(g_app.state == STATE_CHARGED && LEVEL == 3); idle(); WAIT(3000); g_app.s.chip.vset = vset; WAIT(3000); CHECK(safe());
  sim_rx("C,SET,7,0"); WAIT(1500); { char b[16]; snprintf(b, sizeof b, "C,SET,7,%d", was); sim_rx(b); } charge(); WAIT(3000); CHECK(LEVEL == was + 1 && safe() && (sim_reg[0] & 1));
}

static void run(void)
{
  if (getenv("NOR")) { WAIT(1500); idle(); sim_asleep = false; WAIT(5000); restart_test(); }
  if (getenv("BOOTWAKE")) {
    /* EN is connected (see main): awake and with real values already in the first picture */
    CHECK(sim_pulses == 1 && !sim_asleep && g_app.known && g_app.state == STATE_STANDBY && safe() && sim_ms < 2000); shot("8-boot-wake");
    printf("app: first picture after %u ms, pulses %d, asleep %d, known %d, state %d, safe %d, err %d\n", sim_ms, sim_pulses, sim_asleep, g_app.known, g_app.state, safe(), g_app.chip_err); WAIT(8000); CHECK(sim_pulses == 1 && g_app.state == STATE_STANDBY);
    WAIT(580000); CHECK(sim_esp); WAIT(20000); CHECK(!sim_esp);     /* 10 min after a start */
    printf(bad ? "%d checks failed\n" : "app: wake at power-up passed\n", bad); exit(bad != 0);
  }
  /* the used memory chip is being erased, meanwhile everything works */
  CHECK(store_state() == STORE_ERASING);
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
    KEY(KEY_EVENT_S3_CLICK); CHECK(g_app.screen == SCREEN_HISTORY); shot(name("l-history", uk)); KEY(KEY_EVENT_S3_CLICK); CHECK(g_app.screen == SCREEN_HOME);
    sim_reg[0x31] = 0x35; WAIT(2000); shot(name("3-home-full", uk));
    idle(); WAIT(2000); shot(name("9-standby", uk));
    discharge(); WAIT(180000); WAKE(); shot(name("2-home-discharge", uk));
    KEY(KEY_EVENT_S2_LONG);
    for (i = 0; i < 23; i++) {
      if (i == 2 || i % 5 == 2 || i == 20 || i == 22) { char b[24]; snprintf(b, sizeof b, "6-menu%02d", i); shot(name(b, uk)); }
      KEY(KEY_EVENT_S2_CLICK);
      if (i == 2) shot(name("6-menu-edit", uk));
      if (i == 21) { shot(name("a-reset", uk)); }
      if (i == 22) { shot(name("b-about", uk)); }
      /* walk through every value of the row: catches missing characters and texts that do not fit */
      if (i < 21) { int k; for (k = 0; k < 250; k++) { sim_key = KEY_EVENT_S1_CLICK; WAIT(1); }
        for (k = 0; k < 250; k++) { sim_key = KEY_EVENT_S3_CLICK; WAIT(1); }
        /* long S2 drops the value and goes home; the menu keeps its place */
        KEY(KEY_EVENT_S2_LONG); CHECK(g_app.screen == SCREEN_HOME && !g_app.editing && g_app.menu_index == i); KEY(KEY_EVENT_S2_LONG); CHECK(g_app.screen == SCREEN_MENU); }
      else KEY(KEY_EVENT_S2_CLICK);
      KEY(KEY_EVENT_S3_CLICK);
    }
    CHECK(safe() && g_app.s.wifi == 0);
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

  link_test(); wifi_test(); fan_test(); noise_test(); log_test(); rest_test(); charger_test();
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
  sim_nor = malloc(0x1000000); { int k; for (k = 0; k < 0x1000000; k++) sim_nor[k] = (uint8_t)(k * 37 >> 3); }     /* a used chip */
  { FILE *f = getenv("NOR") ? fopen(getenv("NOR"), "rb") : NULL; if (f) { if (fread(sim_nor, 1, 0x1000000, f) != 0x1000000) exit(1); fclose(f); } }
  if (getenv("BOOTWAKE")) { sim_wakeable = true; idle(); }
  return app_main();
}