/*
 * W25Q64JV SPI NOR flash driver on SPI1 (shared with the LCD).
 * Active-low chip select FLASH_CS (PC3). Blocking HAL SPI transactions.
 */
#include "paramdeck_flash.h"

#include "main.h"
#include "paramdeck_port.h"
#include "spi.h"
#include <stddef.h>

#define W25Q_CMD_READ_JEDEC_ID 0x9FU
#define W25Q_CMD_READ_STATUS   0x05U
#define W25Q_CMD_WRITE_ENABLE  0x06U
#define W25Q_CMD_WRITE_DISABLE 0x04U
#define W25Q_CMD_READ_DATA     0x03U
#define W25Q_CMD_PAGE_PROGRAM  0x02U
#define W25Q_CMD_SECTOR_ERASE  0x20U
#define W25Q_CMD_CHIP_ERASE    0xC7U

#define W25Q_SR1_BUSY 0x01U

static PdFlashSnapshot g_snapshot;

static void flash_select(void)
{
    HAL_GPIO_WritePin(FLASH_CS_GPIO_Port, FLASH_CS_Pin, GPIO_PIN_RESET);
}

static void flash_deselect(void)
{
    HAL_GPIO_WritePin(FLASH_CS_GPIO_Port, FLASH_CS_Pin, GPIO_PIN_SET);
}

static void record_hal_status(HAL_StatusTypeDef status)
{
    g_snapshot.hal_status = (uint8_t)status;
    g_snapshot.hal_error = HAL_SPI_GetError(&hspi1);
}

static bool spi_transmit(const uint8_t *data, uint32_t length)
{
    while (length > 0U) {
        uint16_t chunk = length > 0xFFFFU ? 0xFFFFU : (uint16_t)length;
        HAL_StatusTypeDef status = HAL_SPI_Transmit(&hspi1, (uint8_t *)data, chunk,
            PARAMDECK_FLASH_SPI_TIMEOUT_MS);

        if (status != HAL_OK) {
            record_hal_status(status);
            return false;
        }

        data += chunk;
        length -= chunk;
    }

    return true;
}

static bool spi_receive(uint8_t *data, uint32_t length)
{
    while (length > 0U) {
        uint16_t chunk = length > 0xFFFFU ? 0xFFFFU : (uint16_t)length;
        HAL_StatusTypeDef status = HAL_SPI_Receive(&hspi1, data, chunk,
            PARAMDECK_FLASH_SPI_TIMEOUT_MS);

        if (status != HAL_OK) {
            record_hal_status(status);
            return false;
        }

        data += chunk;
        length -= chunk;
    }

    return true;
}

static bool read_status_register(uint8_t *value)
{
    uint8_t command = W25Q_CMD_READ_STATUS;
    bool ok;

    if (value == NULL) {
        return false;
    }

    flash_select();
    ok = spi_transmit(&command, 1U) && spi_receive(value, 1U);
    flash_deselect();

    if (ok) {
        g_snapshot.status_register1 = *value;
    }

    return ok;
}

static bool wait_ready(uint32_t timeout_ms)
{
    uint32_t start = PdPort_GetMilliseconds();

    for (;;) {
        uint8_t sr = 0U;

        if (!read_status_register(&sr)) {
            return false;
        }
        if ((sr & W25Q_SR1_BUSY) == 0U) {
            return true;
        }
        if ((PdPort_GetMilliseconds() - start) >= timeout_ms) {
            return false;
        }
    }
}

static bool write_enable(void)
{
    uint8_t command = W25Q_CMD_WRITE_ENABLE;
    bool ok;

    flash_select();
    ok = spi_transmit(&command, 1U);
    flash_deselect();

    return ok;
}

static bool read_jedec_id(uint8_t id[3])
{
    uint8_t command = W25Q_CMD_READ_JEDEC_ID;
    bool ok;

    if (id == NULL) {
        return false;
    }

    flash_select();
    ok = spi_transmit(&command, 1U) && spi_receive(id, 3U);
    flash_deselect();

    return ok;
}

/* Program one page chunk that must not cross a 256-byte page boundary. */
static bool page_program_page(uint32_t address, const uint8_t *data, uint8_t length)
{
    uint8_t command[4];
    bool ok;

    if (data == NULL || length == 0U || length > PARAMDECK_FLASH_PAGE_SIZE ||
        (address & (PARAMDECK_FLASH_PAGE_SIZE - 1U)) + length > PARAMDECK_FLASH_PAGE_SIZE) {
        return false;
    }

    if (!write_enable()) {
        return false;
    }

    command[0] = W25Q_CMD_PAGE_PROGRAM;
    command[1] = (uint8_t)(address >> 16U);
    command[2] = (uint8_t)(address >> 8U);
    command[3] = (uint8_t)address;

    flash_select();
    ok = spi_transmit(command, sizeof(command)) && spi_transmit(data, length);
    flash_deselect();

    if (!ok) {
        return false;
    }

    return wait_ready(PARAMDECK_FLASH_PROGRAM_TIMEOUT_MS);
}

bool PdFlash_Init(void)
{
    uint8_t id[3] = {0U, 0U, 0U};

    g_snapshot.status = PD_FLASH_STATUS_UNINITIALIZED;
    g_snapshot.jedec_manufacturer = 0U;
    g_snapshot.jedec_memory_type = 0U;
    g_snapshot.jedec_capacity = 0U;
    g_snapshot.status_register1 = 0U;
    g_snapshot.hal_status = (uint8_t)HAL_OK;
    g_snapshot.hal_error = 0U;
    g_snapshot.read_ops = 0U;
    g_snapshot.write_ops = 0U;
    g_snapshot.page_programs = 0U;
    g_snapshot.sector_erases = 0U;
    g_snapshot.chip_erases = 0U;
    g_snapshot.last_op_ms = PdPort_GetMilliseconds();

    flash_deselect();

    if (!read_jedec_id(id)) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    g_snapshot.jedec_manufacturer = id[0];
    g_snapshot.jedec_memory_type = id[1];
    g_snapshot.jedec_capacity = id[2];

    if (id[0] == PARAMDECK_FLASH_EXPECTED_MANUFACTURER &&
        id[1] == PARAMDECK_FLASH_EXPECTED_MEMORY_TYPE &&
        id[2] == PARAMDECK_FLASH_EXPECTED_CAPACITY) {
        g_snapshot.status = PD_FLASH_STATUS_OK;
        return true;
    }

    g_snapshot.status = PD_FLASH_STATUS_NOT_FOUND;
    return false;
}

bool PdFlash_Read(uint32_t address, uint8_t *data, uint32_t length)
{
    uint8_t command[4];
    bool ok;

    if (data == NULL && length > 0U) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    if (length == 0U) {
        return true;
    }

    if (address > PARAMDECK_FLASH_LAST_ADDRESS ||
        length > (PARAMDECK_FLASH_CAPACITY_BYTES - address)) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    if (g_snapshot.status != PD_FLASH_STATUS_OK) {
        return false;
    }

    command[0] = W25Q_CMD_READ_DATA;
    command[1] = (uint8_t)(address >> 16U);
    command[2] = (uint8_t)(address >> 8U);
    command[3] = (uint8_t)address;

    flash_select();
    ok = spi_transmit(command, sizeof(command)) && spi_receive(data, length);
    flash_deselect();

    if (!ok) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    ++g_snapshot.read_ops;
    g_snapshot.last_op_ms = PdPort_GetMilliseconds();
    return true;
}

bool PdFlash_Write(uint32_t address, const uint8_t *data, uint32_t length)
{
    uint32_t current_address;
    uint32_t remaining;

    if (data == NULL && length > 0U) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    if (length == 0U) {
        return true;
    }

    if (address > PARAMDECK_FLASH_LAST_ADDRESS ||
        length > (PARAMDECK_FLASH_CAPACITY_BYTES - address)) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    if (g_snapshot.status != PD_FLASH_STATUS_OK) {
        return false;
    }

    current_address = address;
    remaining = length;

    while (remaining > 0U) {
        uint32_t offset_in_page = current_address & (PARAMDECK_FLASH_PAGE_SIZE - 1U);
        uint32_t space = PARAMDECK_FLASH_PAGE_SIZE - offset_in_page;
        uint32_t chunk = remaining > space ? space : remaining;

        if (!page_program_page(current_address, data, (uint8_t)chunk)) {
            g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
            return false;
        }

        current_address += chunk;
        data += chunk;
        remaining -= chunk;
        ++g_snapshot.page_programs;
    }

    ++g_snapshot.write_ops;
    g_snapshot.last_op_ms = PdPort_GetMilliseconds();
    return true;
}

bool PdFlash_EraseSector(uint32_t address)
{
    uint8_t command[4];
    bool ok;

    if (g_snapshot.status != PD_FLASH_STATUS_OK) {
        return false;
    }

    address &= ~(PARAMDECK_FLASH_SECTOR_SIZE - 1U);

    if (address > PARAMDECK_FLASH_LAST_ADDRESS) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    if (!write_enable()) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    command[0] = W25Q_CMD_SECTOR_ERASE;
    command[1] = (uint8_t)(address >> 16U);
    command[2] = (uint8_t)(address >> 8U);
    command[3] = (uint8_t)address;

    flash_select();
    ok = spi_transmit(command, sizeof(command));
    flash_deselect();

    if (!ok) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    if (!wait_ready(PARAMDECK_FLASH_SECTOR_ERASE_TIMEOUT_MS)) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    ++g_snapshot.sector_erases;
    g_snapshot.last_op_ms = PdPort_GetMilliseconds();
    return true;
}

bool PdFlash_EraseChip(void)
{
    uint8_t command = W25Q_CMD_CHIP_ERASE;
    bool ok;

    if (g_snapshot.status != PD_FLASH_STATUS_OK) {
        return false;
    }

    if (!write_enable()) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    flash_select();
    ok = spi_transmit(&command, 1U);
    flash_deselect();

    if (!ok) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    if (!wait_ready(PARAMDECK_FLASH_CHIP_ERASE_TIMEOUT_MS)) {
        g_snapshot.status = PD_FLASH_STATUS_IO_ERROR;
        return false;
    }

    ++g_snapshot.chip_erases;
    g_snapshot.last_op_ms = PdPort_GetMilliseconds();
    return true;
}

void PdFlash_GetSnapshot(PdFlashSnapshot *snapshot)
{
    if (snapshot != NULL) {
        *snapshot = g_snapshot;
    }
}

const char *PdFlash_StatusText(PdFlashStatus status)
{
    switch (status) {
    case PD_FLASH_STATUS_OK:
        return "OK";
    case PD_FLASH_STATUS_NOT_FOUND:
        return "NOT FOUND";
    case PD_FLASH_STATUS_IO_ERROR:
        return "I/O ERR";
    case PD_FLASH_STATUS_UNINITIALIZED:
    default:
        return "INIT";
    }
}
