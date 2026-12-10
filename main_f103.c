#include "stm32f1xx.h"

/* LED PA1-PA8, tombol PB0/PB1/PB10, buzzer piezo PB6. */
#define LED_MASK       0x01FEU
#define LED_COUNT      8U
#define ALL_ON_MS      5000U
#define DEBOUNCE_MS    15U
#define NOTE_STEP_MS   500U
#define NOTE_SOUND_MS  450U

typedef enum {
    MODE_NORMAL,
    MODE_ALL_ON,
    MODE_MELODY
} AppMode;

static AppMode mode = MODE_NORMAL;
static uint8_t currentLED = 0U;
static uint8_t noteIndex = 0U;
static uint8_t noteSounding = 0U;
static uint32_t lastStep = 0U;
static uint32_t allOnStart = 0U;
static uint32_t noteStart = 0U;
static uint32_t ledInterval = 500U;
static uint32_t timerClockHz = 0U;
static uint32_t buzzerTickHz = 0U;

/* Indeks tombol 0,1,2 berbeda dari nomor pin PB0,PB1,PB10. */
static const uint8_t buttonPins[3] = {0U, 1U, 10U};

/* Do, Re, Mi, Fa, Sol, La, Si, Do tinggi. */
static const uint16_t noteHz[8] = {
    262U, 294U, 330U, 349U, 392U, 440U, 494U, 523U
};

/* Mask langsung untuk GPIO PA1-PA8. */
static const uint16_t noteLEDs[8] = {
    0x0006U, /* Do : LED 1,2 */
    0x000CU, /* Re : LED 2,3 */
    0x0018U, /* Mi : LED 3,4 */
    0x0030U, /* Fa : LED 4,5 */
    0x0060U, /* Sol: LED 5,6 */
    0x00C0U, /* La : LED 6,7 */
    0x0180U, /* Si : LED 7,8 */
    0x01FEU  /* Do : semua LED */
};

/* ---------- GPIO ---------- */
static void gpioInit(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_IOPAEN |
                    RCC_APB2ENR_IOPBEN |
                    RCC_APB2ENR_AFIOEN;

    GPIOA->BRR = LED_MASK;
    GPIOA->CRL = 0x22222220U; /* PA0 analog; PA1-PA7 output */
    GPIOA->CRH = (GPIOA->CRH & ~0xFU) | 0x2U;

    /* PB0, PB1 dan PB10: input pull-up. */
    GPIOB->BSRR = (1U << 0U) | (1U << 1U) | (1U << 10U);
    GPIOB->CRL = (GPIOB->CRL & ~0xFFU) | 0x88U;
    GPIOB->CRH = (GPIOB->CRH & ~(0xFU << 8U)) | (0x8U << 8U);

    /* PB6: output LOW ketika buzzer diam. */
    GPIOB->BRR = (1U << 6U);
    GPIOB->CRL = (GPIOB->CRL & ~(0xFU << 24U)) | (0x2U << 24U);
}

static void showLEDs(uint32_t mask)
{
    GPIOA->ODR = (GPIOA->ODR & ~LED_MASK) | (mask & LED_MASK);
}

static void showOneLED(uint8_t index)
{
    showLEDs(1U << (index + 1U));
}

/* ---------- TIM2: waktu, tanpa ISR tambahan ---------- */
static void timerInit(void)
{
    SystemCoreClockUpdate();
    uint32_t ppre = (RCC->CFGR >> 8U) & 7U;
    uint32_t div = (ppre < 4U) ? 1U : (1U << (ppre - 3U));
    timerClockHz = SystemCoreClock / div;
    if (div != 1U) timerClockHz *= 2U;

    RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
    TIM2->CR1 = 0U;
    TIM2->DIER = 0U;
    TIM2->PSC = timerClockHz / 10000U - 1U;
    TIM2->ARR = 0xFFFFU;
    TIM2->EGR = TIM_EGR_UG;
    TIM2->CNT = 0U;
    TIM2->SR = 0U;
    TIM2->CR1 = TIM_CR1_CEN;
}

static uint32_t timeMs(void)
{
    static uint16_t previous = 0U;
    static uint32_t ms = 0U;
    static uint32_t remainder = 0U;
    uint16_t counter = (uint16_t)TIM2->CNT;

    remainder += (uint16_t)(counter - previous);
    previous = counter;
    ms += remainder / 10U;
    remainder %= 10U;
    return ms;
}

/* ---------- TIM4 CH1: nada pada PB6 ---------- */
static void buzzerStop(void)
{
    TIM4->CCER &= ~TIM_CCER_CC1E;
    TIM4->CR1 &= ~TIM_CR1_CEN;
    GPIOB->BRR = (1U << 6U);
    GPIOB->CRL = (GPIOB->CRL & ~(0xFU << 24U)) | (0x2U << 24U);
    noteSounding = 0U;
}

static void buzzerInit(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM4EN;
    RCC->APB1RSTR |= RCC_APB1RSTR_TIM4RST;
    RCC->APB1RSTR &= ~RCC_APB1RSTR_TIM4RST;
    /* TIM4 tetap di PB6 dan SWD tetap aktif setelah menulis MAPR. */
    AFIO->MAPR &= ~(AFIO_MAPR_TIM4_REMAP | AFIO_MAPR_SWJ_CFG);

    uint32_t divider = timerClockHz / 1000000U;
    if (divider == 0U) divider = 1U;
    buzzerTickHz = timerClockHz / divider;

    TIM4->CR1 = TIM_CR1_ARPE;
    TIM4->DIER = 0U;
    TIM4->PSC = divider - 1U;
    TIM4->ARR = 999U;
    TIM4->CCR1 = 0U;
    TIM4->CCMR1 = (6U << 4U) | TIM_CCMR1_OC1PE;
    TIM4->CCER = 0U;
    TIM4->EGR = TIM_EGR_UG;
    TIM4->SR = 0U;
    buzzerStop();
}

static void buzzerTone(uint16_t frequency)
{
    if (frequency == 0U) {
        buzzerStop();
        return;
    }

    uint32_t period = (buzzerTickHz + frequency / 2U) / frequency;
    if (period < 2U) period = 2U;
    if (period > 65536U) period = 65536U;

    TIM4->CCER &= ~TIM_CCER_CC1E;
    TIM4->CR1 &= ~TIM_CR1_CEN;

    /* 0xA = alternate-function push-pull, 2 MHz. */
    GPIOB->CRL = (GPIOB->CRL & ~(0xFU << 24U)) | (0xAU << 24U);
    TIM4->ARR = period - 1U;
    TIM4->CCR1 = period / 2U;
    TIM4->CNT = 0U;
    TIM4->EGR = TIM_EGR_UG;
    TIM4->SR = 0U;
    TIM4->CCER |= TIM_CCER_CC1E;
    TIM4->CR1 |= TIM_CR1_CEN;
    noteSounding = 1U;
}

/* ---------- Debounce tiga tombol ---------- */
static uint8_t buttonPressed(uint8_t index, uint32_t now)
{
    static uint8_t rawLast[3] = {1U, 1U, 1U};
    static uint8_t stable[3] = {1U, 1U, 1U};
    static uint32_t changed[3] = {0U, 0U, 0U};
    uint8_t raw = (GPIOB->IDR & (1U << buttonPins[index])) ? 1U : 0U;

    if (raw != rawLast[index]) {
        rawLast[index] = raw;
        changed[index] = now;
    }
    if (raw != stable[index] && now - changed[index] >= DEBOUNCE_MS) {
        stable[index] = raw;
        return raw == 0U;
    }
    return 0U;
}

/* ---------- Potensiometer PA0, pembacaan tidak menahan loop ---------- */
static uint8_t adcReady = 0U;
static uint8_t adcBusy = 0U;
static uint32_t adcStart = 0U;

static uint8_t waitADC(uint32_t mask)
{
    uint32_t limit = 100000U;
    while ((ADC1->CR2 & mask) && limit != 0U) --limit;
    return (ADC1->CR2 & mask) == 0U;
}

static void adcInit(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_ADC1EN;
    RCC->CFGR = (RCC->CFGR & ~(3U << 14U)) | (2U << 14U);
    ADC1->CR1 = 0U;
    ADC1->CR2 = ADC_CR2_ADON;
    ADC1->SMPR2 = (ADC1->SMPR2 & ~7U) | 5U;
    ADC1->SQR1 = 0U;
    ADC1->SQR2 = 0U;
    ADC1->SQR3 = 0U;
    for (volatile uint32_t i = 0U; i < 1000U; ++i) __NOP();
    ADC1->CR2 |= ADC_CR2_RSTCAL;
    if (!waitADC(ADC_CR2_RSTCAL)) return;
    ADC1->CR2 |= ADC_CR2_CAL;
    if (!waitADC(ADC_CR2_CAL)) return;
    ADC1->CR2 |= ADC_CR2_EXTTRIG | (7U << 17U);
    adcReady = 1U;
}

static void updatePot(uint32_t now)
{
    if (!adcReady) return;

    if (adcBusy) {
        if (ADC1->SR & ADC_SR_EOC) {
            uint32_t value = ADC1->DR & 0xFFFU;
            ledInterval = 100U + value * 900U / 4095U;
            adcBusy = 0U;
        } else if (now - adcStart >= 10U) {
            adcBusy = 0U;
        }
    }
    if (!adcBusy && now - adcStart >= 20U) {
        adcStart = now;
        adcBusy = 1U;
        ADC1->SR &= ~ADC_SR_EOC;
        ADC1->CR2 |= ADC_CR2_SWSTART;
    }
}

/* ---------- Urutan LED dan melodi ---------- */
static void resetSequence(uint32_t now)
{
    buzzerStop();
    mode = MODE_NORMAL;
    currentLED = 0U;
    lastStep = now;
    showOneLED(currentLED);
}

static void playCurrentNote(uint32_t now)
{
    noteStart = now;
    showLEDs(noteLEDs[noteIndex]);
    buzzerTone(noteHz[noteIndex]);
}

static void updateMelody(uint32_t now)
{
    uint32_t elapsed = now - noteStart;

    /* 450 ms bunyi, lalu 50 ms jeda; LED tetap pada pasangan itu. */
    if (elapsed >= NOTE_STEP_MS) {
        ++noteIndex;
        if (noteIndex >= 8U) {
            resetSequence(now);
        } else {
            playCurrentNote(now);
        }
    } else if (elapsed >= NOTE_SOUND_MS && noteSounding) {
        buzzerStop();
    }
}

static void updateSystem(uint32_t now, uint8_t reset,
                         uint8_t allOn, uint8_t melody)
{
    /* Reset dari mode mana pun dan hentikan buzzer jika sedang berbunyi. */
    if (reset) {
        resetSequence(now);
        return;
    }

    /* Tombol efek diabaikan sampai mode khusus selesai. */
    if (mode == MODE_ALL_ON) {
        if (now - allOnStart >= ALL_ON_MS) resetSequence(now);
        return;
    }
    if (mode == MODE_MELODY) {
        updateMelody(now);
        return;
    }

    if (allOn) {
        mode = MODE_ALL_ON;
        allOnStart = now;
        buzzerStop();
        showLEDs(LED_MASK);
        return;
    }
    if (melody) {
        mode = MODE_MELODY;
        noteIndex = 0U;
        playCurrentNote(now);
        return;
    }
    if (now - lastStep >= ledInterval) {
        currentLED = (currentLED + 1U) % LED_COUNT;
        lastStep = now;
        showOneLED(currentLED);
    }
}

/* ---------- Satu-satunya main() ---------- */
int main(void)
{
    gpioInit();
    timerInit();
    buzzerInit();
    adcInit();
    resetSequence(timeMs());

    while (1) {
        uint32_t now = timeMs();
        uint8_t reset = buttonPressed(0U, now);  /* PB0  */
        uint8_t allOn = buttonPressed(1U, now);  /* PB1  */
        uint8_t melody = buttonPressed(2U, now); /* PB10 */
        updateSystem(now, reset, allOn, melody);
        updatePot(now);
    }
}

/* Wokwi LED melody version 20261203 */
