#include "sim.h"
#include "board.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

uint8_t sim_reg[256];
bool sim_asleep;
int sim_stuck = -1, sim_drop, sim_erases, sim_writes;
uint32_t sim_ms, sim_unsafe_ms;
static int transfers;

void sim_chip_reset(void)
{
  memset(sim_reg, 0, sizeof(sim_reg));
  sim_reg[0x00] = 0x9D; sim_reg[0x02] = 170; sim_reg[0x03] = 97; sim_reg[0x04] = 0xA8 | 6;
  sim_reg[0x06] = 4; sim_reg[0x08] = 0x29; sim_reg[0x0A] = 0x4A; sim_reg[0x0B] = 0xF5; sim_reg[0x0C] = 0xB5;
  sim_reg[0x17] = 0x92; sim_reg[0x22] = 0xC1; sim_reg[0x39] = 3; sim_reg[0x77] = 0x80;
}

void sim_flash_init(void)
{
  void *p = mmap((void *)0x0800F000UL, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
  if (p != (void *)0x0800F000UL) { perror("mmap"); exit(2); }
  memset(p, 0xFF, 0x1000);
}

int HAL_FLASH_Unlock(void) { return 0; }
int HAL_FLASH_Lock(void) { return 0; }
int HAL_FLASH_Erase(FLASH_EraseInitTypeDef *e, uint32_t *err) { (void)err; sim_erases++; memset((void *)(uintptr_t)e->PageAddress, 0xFF, 128); return 0; }
int HAL_FLASH_Program(uint32_t type, uint32_t addr, uint32_t *data) { (void)type; memcpy((void *)(uintptr_t)addr, data, 128); return 0; }

static void pass(uint32_t ms)
{
  if (!sim_asleep && (sim_reg[0] & 1) && ((sim_reg[4] & 7) != 4 || sim_reg[2] > 115)) sim_unsafe_ms += ms;
  sim_ms += ms;
}
void delay_ms(uint32_t ms) { pass(ms); }

static bool line(void)
{
  pass(2);
  transfers++;
  return !sim_asleep && !(sim_drop && transfers % sim_drop == 0);
}
bool sw_i2c_read_reg1(uint8_t dev, uint8_t reg, uint8_t *v) { if (dev != 0x75 || !line()) return false; *v = sim_reg[reg]; return true; }
bool sw_i2c_write_reg1(uint8_t dev, uint8_t reg, uint8_t v)
{
  if (dev != 0x75 || !line()) return false;
  sim_writes++;
  if (reg == 0 && (v & 0x40)) { printf("FAIL: reset bit written\n"); exit(1); }
  if (reg == 0x38) { sim_reg[reg] &= (uint8_t)~v; return true; }
  if (reg != sim_stuck) sim_reg[reg] = v;
  return true;
}
bool sw_i2c_write_then_read(uint8_t dev, const uint8_t *tx, uint16_t n, uint8_t *rx, uint16_t m) { (void)n; (void)m; return sw_i2c_read_reg1(dev, tx[0], rx); }