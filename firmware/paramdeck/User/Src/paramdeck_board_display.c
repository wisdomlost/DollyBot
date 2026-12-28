#include "paramdeck_board_display.h"

#include "main.h"
#include "paramdeck_display_port.h"
#include "spi.h"

#define ST_CMD_SWRESET 0x01U
#define ST_CMD_SLPIN   0x10U
#define ST_CMD_SLPOUT  0x11U
#define ST_CMD_INVOFF  0x20U
#define ST_CMD_INVON   0x21U
#define ST_CMD_CASET   0x2AU
#define ST_CMD_PASET   0x2BU
#define ST_CMD_RAMWR   0x2CU
#define ST_CMD_MADCTL  0x36U
#define ST_CMD_COLMOD  0x3AU
#define ST_CMD_DISPOFF 0x28U
#define ST_CMD_DISPON  0x29U
#define ST_CMD_NORON   0x13U

static void lcd_select(void)
{
    HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, GPIO_PIN_RESET);
}

static void lcd_deselect(void)
{
    HAL_GPIO_WritePin(LCD_CS_GPIO_Port, LCD_CS_Pin, GPIO_PIN_SET);
}

static bool spi_write(const uint8_t *data, uint32_t length)
{
    while (length > 0U) {
        uint16_t chunk = length > 0xFFFFU ? 0xFFFFU : (uint16_t)length;

        if (HAL_SPI_Transmit(&hspi1, (uint8_t *)data, chunk, PARAMDECK_DISPLAY_SPI_TIMEOUT_MS) != HAL_OK) {
            return false;
        }

        data += chunk;
        length -= chunk;
    }

    return true;
}

static bool write_command(uint8_t command)
{
    HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, GPIO_PIN_RESET);
    return spi_write(&command, 1U);
}

static bool write_data(const uint8_t *data, uint32_t length)
{
    if (length == 0U) {
        return true;
    }

    HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, GPIO_PIN_SET);
    return spi_write(data, length);
}

static bool write_u8(uint8_t value)
{
    return write_data(&value, 1U);
}

static bool write_u16(uint16_t value)
{
    uint8_t bytes[2];

    bytes[0] = (uint8_t)(value >> 8);
    bytes[1] = (uint8_t)(value & 0xFFU);

    return write_data(bytes, 2U);
}

static void reset_panel(void)
{
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
    HAL_Delay(PARAMDECK_DISPLAY_RESET_SETTLE_MS);
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_RESET);
    HAL_Delay(PARAMDECK_DISPLAY_RESET_LOW_MS);
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
    HAL_Delay(PARAMDECK_DISPLAY_RESET_HIGH_MS);
}

bool PdDisplayLow_Init(void)
{
    lcd_deselect();
    HAL_GPIO_WritePin(LCD_DC_GPIO_Port, LCD_DC_Pin, GPIO_PIN_RESET);

    reset_panel();

    lcd_select();

    if (!write_command(ST_CMD_SWRESET)) {
        lcd_deselect();
        return false;
    }
    HAL_Delay(PARAMDECK_DISPLAY_SWRESET_DELAY_MS);

    if (!write_command(ST_CMD_SLPOUT)) {
        lcd_deselect();
        return false;
    }
    HAL_Delay(PARAMDECK_DISPLAY_SLPOUT_DELAY_MS);

    if (!write_command(ST_CMD_COLMOD) || !write_u8(0x55U)) {
        lcd_deselect();
        return false;
    }

    if (!write_command(ST_CMD_MADCTL) || !write_u8((uint8_t)PARAMDECK_DISPLAY_MADCTL)) {
        lcd_deselect();
        return false;
    }

#if PARAMDECK_DISPLAY_INVERT_COLORS
    if (!write_command(ST_CMD_INVON)) {
#else
    if (!write_command(ST_CMD_INVOFF)) {
#endif
        lcd_deselect();
        return false;
    }

    if (!write_command(ST_CMD_NORON)) {
        lcd_deselect();
        return false;
    }
    HAL_Delay(PARAMDECK_DISPLAY_NORON_DELAY_MS);

    if (!write_command(ST_CMD_DISPON)) {
        lcd_deselect();
        return false;
    }
    HAL_Delay(PARAMDECK_DISPLAY_DISPON_DELAY_MS);

    lcd_deselect();
    return true;
}

bool PdDisplayLow_SetAddressWindow(uint16_t x, uint16_t y, uint16_t width, uint16_t height)
{
    uint16_t x2;
    uint16_t y2;

    if (width == 0U || height == 0U) {
        return false;
    }

    x2 = (uint16_t)(x + width - 1U);
    y2 = (uint16_t)(y + height - 1U);

    lcd_select();

    if (!write_command(ST_CMD_CASET) || !write_u16(x) || !write_u16(x2)) {
        lcd_deselect();
        return false;
    }

    if (!write_command(ST_CMD_PASET) || !write_u16(y) || !write_u16(y2)) {
        lcd_deselect();
        return false;
    }

    if (!write_command(ST_CMD_RAMWR)) {
        lcd_deselect();
        return false;
    }

    lcd_deselect();
    return true;
}

bool PdDisplayLow_WritePixels(const uint8_t *data, uint32_t length)
{
    bool ok;

    if (data == 0 && length > 0U) {
        lcd_deselect();
        return false;
    }

    lcd_select();
    ok = write_data(data, length);
    lcd_deselect();

    return ok;
}

void PdDisplayLow_Shutdown(void)
{
    lcd_select();
    (void)write_command(ST_CMD_DISPOFF);
    HAL_Delay(PARAMDECK_DISPLAY_DISPOFF_DELAY_MS);
    (void)write_command(ST_CMD_SLPIN);
    lcd_deselect();
}
