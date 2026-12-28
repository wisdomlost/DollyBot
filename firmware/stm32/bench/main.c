/* Stand-only firmware. One external reset requests one LF, RF, LR, RR sequence. */
#include "wheel_bench.h"
#include "motor_map.h"
#include "stm32f405xx.h"

_Static_assert(PIN_RESET == RCC_CSR_PINRSTF &&
               RESET_CAUSES == (RCC_CSR_PINRSTF | RCC_CSR_BORRSTF | RCC_CSR_PORRSTF |
                                RCC_CSR_SFTRSTF | RCC_CSR_IWDGRSTF | RCC_CSR_WWDGRSTF |
                                RCC_CSR_LPWRRSTF), "Check reset flags");

volatile Bench bench;
static volatile bool timer_done;
static volatile uint32_t pwm_groups;

static void outputs_off(void) {
    board_stop();
    TIM8->DIER = 0;
    TIM8->CR1 = 0;
    TIM7->CR1 = 0;
}

/* Each group ends in hardware at CNT=0 (PWM2 low), even on a CPU halt.
   Restart only until the independent per-wheel timer expires. */
void TIM8_UP_TIM13_IRQHandler(void) {
    if (!(TIM8->SR & TIM_SR_UIF))
        return;
    TIM8->SR = 0;
    if ((TIM8->DIER & TIM_DIER_UIE) && !timer_done && pwm_groups < UPDATES &&
        (TIM7->CR1 & TIM_CR1_CEN) && !(TIM7->SR & TIM_SR_UIF)) {
        TIM8->CR1 = TIM_CR1_URS | TIM_CR1_OPM | TIM_CR1_CEN;
        ++pwm_groups;
    }
}

/* Independent cutoff for driver enable, including if the main loop stops. */
void TIM7_IRQHandler(void) {
    TIM7->SR = 0;
    outputs_off();
    timer_done = true;
}

/* Use the same per-wheel sign as wheel_control(). BSRR[31:16] drives a pin low. */
static uint32_t forward_dir(unsigned pin, int sign) {
    return 1u << (pin + (sign > 0 ? 0u : 16u));
}

static void configure_bench(void) {
    board_stop();
    GPIOA->BSRR = 1u << (12 + 16);
    GPIOA->MODER = (GPIOA->MODER & ~(3u << 24)) | (1u << 24); /* PA12 buzzer, off */
    NVIC_DisableIRQ(USART3_IRQn);
    USART3->CR1 = 0;
    USART3->CR3 = 0;
    DMA1_Stream1->CR &= ~DMA_SxCR_EN;
    GPIOC->BSRR = 1u << (15 + 16);
    TIM12->CCER = 0;
    TIM12->CR1 = 0;
    RCC->APB1ENR |= RCC_APB1ENR_TIM7EN;
    (void)RCC->APB1ENR;
    outputs_off();
    DBGMCU->APB1FZ &= ~(DBGMCU_APB1_FZ_DBG_TIM5_STOP | DBGMCU_APB1_FZ_DBG_TIM7_STOP);
    DBGMCU->APB2FZ &= ~DBGMCU_APB2_FZ_DBG_TIM8_STOP;

    TIM7->PSC = TIMER_HZ / CUTOFF_HZ - 1;
    TIM7->ARR = CUTOFF_TICKS - 1;
    TIM7->EGR = TIM_EGR_UG;
    TIM7->SR = 0;
    TIM7->DIER = TIM_DIER_UIE;
    NVIC_SetPriority(TIM7_IRQn, 0);
    NVIC_EnableIRQ(TIM7_IRQn);

    const int *sign = geometry.motor_sign;
    GPIOB->BSRR = forward_dir(0, sign[motor_wheel_by_channel[0]]) |
                  forward_dir(1, sign[motor_wheel_by_channel[1]]);
    GPIOC->BSRR = forward_dir(4, sign[motor_wheel_by_channel[2]]) |
                  forward_dir(5, sign[motor_wheel_by_channel[3]]);
    GPIOC->PUPDR = (GPIOC->PUPDR & ~(0xffu << 12)) | (0xaau << 12);
    TIM8->CR1 = TIM_CR1_URS | TIM_CR1_OPM;
    TIM8->SMCR = 0;
    TIM8->PSC = 0;
    TIM8->ARR = PWM_TICKS - 1;
    TIM8->RCR = PERIODS_PER_UPDATE - 1;
    TIM8->CCMR1 = TIM_CCMR1_OC1M | TIM_CCMR1_OC2M;
    TIM8->CCMR2 = TIM_CCMR2_OC3M | TIM_CCMR2_OC4M;
    TIM8->CCER = 0x1111;
    TIM8->CCR1 = TIM8->CCR2 = TIM8->CCR3 = TIM8->CCR4 = PWM_TICKS;
    TIM8->EGR = TIM_EGR_UG;
    TIM8->SR = 0;
    NVIC_SetPriority(TIM8_UP_TIM13_IRQn, 0);
    NVIC_EnableIRQ(TIM8_UP_TIM13_IRQn);
}

/* QMB-09B-05, passive. Use the existing 1 MHz TIM5 timebase before enabling
   the motors so tone generation never interrupts a wheel measurement. */
static void beep_once(void) {
    enum { HALF_US = 185, CYCLES = 1080 }; /* ~2.7 kHz, 50% duty, 399.6 ms */
    uint32_t start = TIM5->CNT;
    for (unsigned edge = 0; edge < 2 * CYCLES; ++edge) {
        GPIOA->BSRR = 1u << (12 + ((edge & 1u) ? 16 : 0));
        while (TIM5->CNT - start < (edge + 1) * HALF_US) {
        }
    }
}

static bool start_slot(uint32_t *start) {
    unsigned slot = bench.slot;
    if (bench.phase != RUNNING || slot >= WHEEL_COUNT || (TIM8->BDTR & TIM_BDTR_MOE) ||
        (TIM7->CR1 & TIM_CR1_CEN) || (TIM8->CR1 & TIM_CR1_CEN) ||
        (DBGMCU->APB2FZ & DBGMCU_APB2_FZ_DBG_TIM8_STOP) ||
        (DBGMCU->APB1FZ & (DBGMCU_APB1_FZ_DBG_TIM5_STOP | DBGMCU_APB1_FZ_DBG_TIM7_STOP)))
        return false;

    /* Reload both one-shots while the driver and PWM outputs are disabled. */
    __disable_irq();
    TIM7->CR1 = TIM_CR1_URS | TIM_CR1_OPM;
    TIM7->EGR = TIM_EGR_UG;
    TIM7->SR = 0;
    TIM8->CR1 = TIM_CR1_URS | TIM_CR1_OPM;
    TIM8->CCR1 = bench_compare(slot, 0); /* PC6 LF */
    TIM8->CCR2 = bench_compare(slot, 1); /* PC7 RR */
    TIM8->CCR3 = bench_compare(slot, 2); /* PC8 LR */
    TIM8->CCR4 = bench_compare(slot, 3); /* PC9 RF */
    TIM8->EGR = TIM_EGR_UG;
    TIM8->SR = 0;
    timer_done = false;
    pwm_groups = 1;
    TIM8->DIER = TIM_DIER_UIE;
    TIM8->BDTR = TIM_BDTR_MOE;
    *start = TIM5->CNT;
    TIM7->CR1 = TIM_CR1_URS | TIM_CR1_OPM | TIM_CR1_CEN;
    GPIOA->BSRR = 1u << 10;
    TIM8->CR1 = TIM_CR1_URS | TIM_CR1_OPM | TIM_CR1_CEN;
    __enable_irq();
    return true;
}

int main(void) {
    uint32_t csr = RCC->CSR;
    RCC->CSR |= RCC_CSR_RMVF;
    board_init();
    configure_bench();
    bool imu_passed = bench_imu_check(csr);
    if (imu_passed)
        beep_once();
    /* Refresh battery and encoder baseline after the tone, before motion. */
    Sensors s = board_sample();
    bench_init(&bench, csr, &s);
    bench.imu_passed = imu_passed;
    while (bench.phase == RUNNING) {
        uint32_t slot = bench.slot, start;
        if (!start_slot(&start)) {
            outputs_off();
            bench.phase = TIMER_ERROR;
            break;
        }
        while (bench.phase == RUNNING && bench.slot == slot) {
            __WFI();
            s = board_sample();
            bool done = timer_done;
            bench_update(&bench, TIM5->CNT - start, &s, done, pwm_groups);
        }
        outputs_off();
    }
    for (;;)
        __WFI();
}
