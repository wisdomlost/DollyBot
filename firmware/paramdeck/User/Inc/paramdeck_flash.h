#ifndef PARAMDECK_FLASH_H
#define PARAMDECK_FLASH_H

#include <stdbool.h>
#include <stdint.h>

#ifndef PARAMDECK_FLASH_EXPECTED_MANUFACTURER
#define PARAMDECK_FLASH_EXPECTED_MANUFACTURER 0xEFU
#endif

#ifndef PARAMDECK_FLASH_EXPECTED_MEMORY_TYPE
#define PARAMDECK_FLASH_EXPECTED_MEMORY_TYPE 0x40U
#endif

/* W25Q64JV density byte; a few IM variants report 0x16 instead of 0x17. */
#ifndef PARAMDECK_FLASH_EXPECTED_CAPACITY
#define PARAMDECK_FLASH_EXPECTED_CAPACITY 0x17U
#endif

#ifndef PARAMDECK_FLASH_PAGE_SIZE
#define PARAMDECK_FLASH_PAGE_SIZE 256U
#endif

#ifndef PARAMDECK_FLASH_SECTOR_SIZE
#define PARAMDECK_FLASH_SECTOR_SIZE 4096U
#endif

#ifndef PARAMDECK_FLASH_CAPACITY_BYTES
#define PARAMDECK_FLASH_CAPACITY_BYTES (8U * 1024U * 1024U)
#endif

#ifndef PARAMDECK_FLASH_LAST_ADDRESS
#define PARAMDECK_FLASH_LAST_ADDRESS (PARAMDECK_FLASH_CAPACITY_BYTES - 1U)
#endif

#ifndef PARAMDECK_FLASH_SPI_TIMEOUT_MS
#define PARAMDECK_FLASH_SPI_TIMEOUT_MS 100U
#endif

#ifndef PARAMDECK_FLASH_PROGRAM_TIMEOUT_MS
#define PARAMDECK_FLASH_PROGRAM_TIMEOUT_MS 500U
#endif

#ifndef PARAMDECK_FLASH_SECTOR_ERASE_TIMEOUT_MS
#define PARAMDECK_FLASH_SECTOR_ERASE_TIMEOUT_MS 1000U
#endif

#ifndef PARAMDECK_FLASH_CHIP_ERASE_TIMEOUT_MS
#define PARAMDECK_FLASH_CHIP_ERASE_TIMEOUT_MS 120000U
#endif

typedef enum {
    PD_FLASH_STATUS_UNINITIALIZED = 0,
    PD_FLASH_STATUS_OK,
    PD_FLASH_STATUS_NOT_FOUND,
    PD_FLASH_STATUS_IO_ERROR
} PdFlashStatus;

typedef struct {
    PdFlashStatus status;
    uint8_t jedec_manufacturer;
    uint8_t jedec_memory_type;
    uint8_t jedec_capacity;
    uint8_t status_register1;
    uint8_t hal_status;
    uint32_t hal_error;
    uint32_t read_ops;
    uint32_t write_ops;
    uint32_t page_programs;
    uint32_t sector_erases;
    uint32_t chip_erases;
    uint32_t last_op_ms;
} PdFlashSnapshot;

bool PdFlash_Init(void);
bool PdFlash_Read(uint32_t address, uint8_t *data, uint32_t length);
bool PdFlash_Write(uint32_t address, const uint8_t *data, uint32_t length);
bool PdFlash_EraseSector(uint32_t address);
bool PdFlash_EraseChip(void);
void PdFlash_GetSnapshot(PdFlashSnapshot *snapshot);
const char *PdFlash_StatusText(PdFlashStatus status);

#endif /* PARAMDECK_FLASH_H */
