#ifndef SIM_H
#define SIM_H
#include <stdint.h>
#include <stdbool.h>
extern uint8_t sim_reg[256];
extern bool sim_asleep;          /* the chip does not answer */
extern int sim_stuck;            /* writes to this register are lost, -1 = none */
extern int sim_drop;             /* every n-th transfer fails, 0 = none */
extern int sim_erases;
extern uint32_t sim_ms;
extern uint32_t sim_unsafe_ms;   /* time charging was enabled with wrong cells or voltage */
extern int sim_writes;
void sim_chip_reset(void);       /* registers go back to 6S 4.20 V, as after a battery cut */
void sim_flash_init(void);
void sim_missing(int font, int code);
void sim_overflow(const char *text, int a, int b, int x0, int x1);
void sim_step(void);             /* the script, called from the main loop */
extern bool sim_int;
extern int sim_key;              /* event to deliver */
extern bool sim_down[3];
extern bool sim_light, sim_fan;
extern uint16_t sim_adc;         /* the thermistor of the display board */
extern int sim_noise;            /* 1: single conversions are wrong, 2: also whole samples */
extern uint16_t sim_fb[172][320];
extern uint16_t sim_lit[172][320];   /* what was on the panel when the light came on */
extern uint32_t sim_bytes;       /* sent to the panel */
extern char sim_tx[2][256];      /* last lines sent to the ESP: S, P */
extern int sim_lines[2];
extern bool sim_wakeable;        /* EN is connected */
extern int sim_pulses;
extern bool sim_esp;             /* the ESP has power */
extern uint8_t *sim_nor;         /* 16 MB of the journal */
extern bool sim_nor_there;
extern int sim_nor_erases;
void sim_rx(const char *body);   /* "$" and the checksum are added */
void sim_rx_raw(const char *text);
#endif