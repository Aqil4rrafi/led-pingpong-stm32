#include <stdint.h>

#define REG32(address) (*(volatile uint32_t *)(address))
#define RCC_AHB1ENR REG32(0x40023830u)
#define RCC_APB2ENR REG32(0x40023844u)
#define GPIOA_MODER REG32(0x40020000u)
#define GPIOA_PUPDR REG32(0x4002000Cu)
#define ADC1_SR    REG32(0x40012000u)
#define ADC1_CR1   REG32(0x40012004u)
#define ADC1_CR2   REG32(0x40012008u)
#define ADC1_SMPR2 REG32(0x40012010u)
#define ADC1_SQR1  REG32(0x4001202Cu)
#define ADC1_SQR3  REG32(0x40012034u)
#define ADC1_DR    REG32(0x4001204Cu)
#define ADC_CCR    REG32(0x40012304u)
#define SYST_CSR   REG32(0xE000E010u)
#define SYST_RVR   REG32(0xE000E014u)
#define SYST_CVR   REG32(0xE000E018u)

enum {
    ADC_EOC = 1u << 1,
    ADC_ADON = 1u,
    ADC_SWSTART = 1u << 30,
    SYST_COUNTFLAG = 1u << 16
};

/* Reading ADC1_DR clears EOC. Inspect this saved copy instead. */
volatile uint32_t adc_dr_raw;
volatile uint32_t adc_sample_count;
volatile uint32_t adc_timeout_count;

static void wait_ms(uint32_t ms)
{
    SYST_CVR = 0u;
    while (ms-- != 0u) {
        while ((SYST_CSR & SYST_COUNTFLAG) == 0u) {
        }
    }
}

int main(void)
{
    RCC_AHB1ENR |= 1u; /* GPIOA */
    (void)RCC_AHB1ENR;
    GPIOA_PUPDR &= ~3u;
    GPIOA_MODER |= 3u;  /* PA0 analog */

    RCC_APB2ENR |= 1u << 8; /* ADC1 */
    (void)RCC_APB2ENR;
    ADC_CCR = 1u << 16; /* PCLK2 / 4 = 4 MHz at reset-default HSI */
    ADC1_CR1 = 0u;      /* 12-bit, scan disabled */
    ADC1_CR2 = 0u;      /* Right alignment, software start, single, no DMA */
    ADC1_SMPR2 = 7u;    /* Channel 0, 480 cycles */
    ADC1_SQR1 = 0u;     /* One conversion per sequence */
    ADC1_SQR3 = 0u;     /* First channel: ADC1_IN0 */

    SYST_RVR = 16000u - 1u; /* 1 ms at 16 MHz */
    SYST_CVR = 0u;
    SYST_CSR = (1u << 2) | 1u; /* Core clock, no interrupt */

    for (;;) {
        ADC1_SR = 0u;
        ADC1_CR2 = ADC_ADON;
        wait_ms(1u); /* ADC startup time before software start */
        ADC1_CR2 = ADC_ADON | ADC_SWSTART;

        uint32_t remaining_ms = 100u;
        while ((ADC1_SR & ADC_EOC) == 0u && remaining_ms != 0u) {
            if ((SYST_CSR & SYST_COUNTFLAG) != 0u) {
                --remaining_ms;
            }
        }
        if ((ADC1_SR & ADC_EOC) != 0u) {
            adc_dr_raw = ADC1_DR;
            ++adc_sample_count;
        } else {
            ++adc_timeout_count;
        }

        ADC1_CR2 = 0u;
        wait_ms(100u);
    }
}
