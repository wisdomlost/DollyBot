#include "board_imu.h"

#include "main.h"

/* Register-level ICM-42688-P initialization, matching the main DollyBot firmware. */
static bool imu_ok, spi_error;

static void pin(GPIO_TypeDef *g, unsigned n, unsigned mode, unsigned af)
{
  unsigned shift = n * 2U;
  g->MODER = (g->MODER & ~(3U << shift)) | (mode << shift);
  if (mode == 2U)
  {
    unsigned a = n / 8U, b = 4U * (n % 8U);
    g->AFR[a] = (g->AFR[a] & ~(15U << b)) | (af << b);
    g->OSPEEDR |= 2U << shift;
  }
}

static void gpio(GPIO_TypeDef *g, unsigned n, bool high)
{
  g->BSRR = 1U << (n + (high ? 0U : 16U));
}

static void delay_ms(unsigned n)
{
  HAL_Delay(n);
}

static uint8_t spi(uint8_t data)
{
  unsigned timeout = 10000U;
  while (!(SPI2->SR & SPI_SR_TXE) && --timeout)
  {
  }
  if (!timeout)
  {
    spi_error = true;
    return 0U;
  }
  SPI2->DR = data;
  timeout = 10000U;
  while (!(SPI2->SR & SPI_SR_RXNE) && --timeout)
  {
  }
  if (!timeout)
  {
    spi_error = true;
    return 0U;
  }
  return (uint8_t)SPI2->DR;
}

static void imu_write(uint8_t reg, uint8_t value)
{
  gpio(GPIOC, 12, false);
  spi(reg);
  spi(value);
  gpio(GPIOC, 12, true);
}

static void imu_read(uint8_t reg, uint8_t *p, unsigned n)
{
  gpio(GPIOC, 12, false);
  spi((uint8_t)(reg | 0x80U));
  while (n--)
  {
    *p++ = spi(0U);
  }
  gpio(GPIOC, 12, true);
}

bool board_imu_init(void)
{
  enum
  {
    GYRO_CONFIG0_1KHZ_2000DPS = 0x06,
    ACCEL_CONFIG0_1KHZ_8G = 0x26,
    PWR_MGMT0_LOW_NOISE_6AXIS = 0x0F
  };
  uint8_t who, power, gyro_config;

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_SPI2_CLK_ENABLE();

  imu_ok = false;
  spi_error = false;

  pin(GPIOB, 13, 2, 5);
  pin(GPIOC, 2, 2, 5);
  pin(GPIOC, 3, 2, 5);
  gpio(GPIOC, 12, true);
  pin(GPIOC, 12, 1, 0);
  pin(GPIOA, 4, 0, 0);
  SPI2->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | (3U << 3) | SPI_CR1_SPE;
  delay_ms(10);

  imu_write(0x76, 0);
  imu_read(0x75, &who, 1);
  imu_write(0x4F, GYRO_CONFIG0_1KHZ_2000DPS);
  imu_write(0x50, ACCEL_CONFIG0_1KHZ_8G);
  imu_write(0x4E, PWR_MGMT0_LOW_NOISE_6AXIS);
  delay_ms(50);

  imu_read(0x4E, &power, 1);
  imu_read(0x4F, &gyro_config, 1);
  imu_ok = who == 0x47 && power == PWR_MGMT0_LOW_NOISE_6AXIS &&
           gyro_config == GYRO_CONFIG0_1KHZ_2000DPS && !spi_error;
  return imu_ok;
}
