/* Just enough of the HAL to run the firmware logic on a PC. */
#ifndef STUB_HAL_H
#define STUB_HAL_H
#include <stdint.h>
#include <stdbool.h>
#define FLASH_PAGE_SIZE 128U
#define HAL_OK 0
#define FLASH_TYPEERASE_PAGEERASE 0U
#define FLASH_TYPEPROGRAM_PAGE 0U
typedef struct { uint32_t TypeErase, PageAddress, NbPages; } FLASH_EraseInitTypeDef;
int HAL_FLASH_Unlock(void);
int HAL_FLASH_Lock(void);
int HAL_FLASH_Erase(FLASH_EraseInitTypeDef *e, uint32_t *err);
int HAL_FLASH_Program(uint32_t type, uint32_t addr, uint32_t *data);
#define __WFI() ((void)0)
#define __enable_irq() ((void)0)
#endif