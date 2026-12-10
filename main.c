#include <stdint.h>

#include "oled_ui.h"
#include "potentiometer.h"

#define REG32(address) (*(volatile uint32_t *)(address))
#define RCC_AHB1ENR    REG32(0x40023830U)
#define RCC_APB1ENR    REG32(0x40023840U)
#define RCC_APB1RSTR   REG32(0x40023820U)
#define RCC_APB2ENR    REG32(0x40023844U)
#define GPIOA_BSRR     REG32(0x40020018U)
#define GPIOA_MODER    REG32(0x40020000U)
#define GPIOA_OSPEEDR  REG32(0x40020008U)
#define GPIOA_OTYPER   REG32(0x40020004U)
#define GPIOA_PUPDR    REG32(0x4002000CU)
#define GPIOB_AFRL     REG32(0x40020420U)
#define GPIOB_BSRR     REG32(0x40020418U)
#define GPIOB_IDR      REG32(0x40020410U)
#define GPIOB_MODER    REG32(0x40020400U)
#define GPIOB_OSPEEDR  REG32(0x40020408U)
#define GPIOB_OTYPER   REG32(0x40020404U)
#define GPIOB_PUPDR    REG32(0x4002040CU)
#define TIM2_ARR       REG32(0x4000002CU)
#define TIM2_CNT       REG32(0x40000024U)
#define TIM2_CR1       REG32(0x40000000U)
#define TIM2_DIER      REG32(0x4000000CU)
#define TIM2_EGR       REG32(0x40000014U)
#define TIM2_PSC       REG32(0x40000028U)
#define TIM2_SR        REG32(0x40000010U)
#define TIM3_CR1       REG32(0x40000400U)
#define TIM3_DIER      REG32(0x4000040CU)
#define TIM3_SR        REG32(0x40000410U)
#define TIM3_EGR       REG32(0x40000414U)
#define TIM3_CCMR1     REG32(0x40000418U)
#define TIM3_PSC       REG32(0x40000428U)
#define TIM3_ARR       REG32(0x4000042CU)
#define TIM3_CCR1      REG32(0x40000434U)
#define TIM4_ARR       REG32(0x4000082CU)
#define TIM4_CCER      REG32(0x40000820U)
#define TIM4_CCMR1     REG32(0x40000818U)
#define TIM4_CCR1      REG32(0x40000834U)
#define TIM4_CNT       REG32(0x40000824U)
#define TIM4_CR1       REG32(0x40000800U)
#define TIM4_DIER      REG32(0x4000080CU)
#define TIM4_EGR       REG32(0x40000814U)
#define TIM4_PSC       REG32(0x40000828U)
#define TIM4_SR        REG32(0x40000810U)
#define ADC1_CR1       REG32(0x40012004U)
#define ADC1_CR2       REG32(0x40012008U)
#define ADC1_DR        REG32(0x4001204CU)
#define ADC1_SMPR2     REG32(0x40012010U)
#define ADC1_SQR1      REG32(0x4001202CU)
#define ADC1_SQR2      REG32(0x40012030U)
#define ADC1_SQR3      REG32(0x40012034U)
#define ADC1_SR        REG32(0x40012000U)
#define ADC_CCR        REG32(0x40012304U)
#define NVIC_ISER0     REG32(0xE000E100U)
#define SCB_VTOR       REG32(0xE000ED08U)

enum {
    BUZZER_PIN = 1U << 6U,
    BUZZER_MODE_MASK = 3U << 12U,
    BUZZER_OUTPUT = 1U << 12U,
    BUZZER_ALT_FUNCTION = 2U << 12U,
    RCC_TIM2 = 1U,
    RCC_TIM3 = 1U << 1U,
    RCC_TIM4 = 1U << 2U,
    TIM_CR1_CEN = 1U,
    TIM_CR1_URS = 1U << 2U,
    TIM_CR1_ARPE = 1U << 7U,
    TIM_EGR_UG = 1U,
    TIM_UPDATE = 1U,
    TIM_COMPARE_1 = 1U << 1U,
    TIM3_IRQ = 29U,
    TIM_CCER_CC1E = 1U,
    TIM_CCMR1_OC1PE = 1U << 3U,
    ADC_EOC = 1U << 1U,
    ADC_ADON = 1U,
    ADC_SWSTART = 1U << 30U
};


/* LED PA1-PA8; tombol PB0/PB1/PB10/PB15; buzzer piezo PB6. */
#define LED_MASK       0x01FEU
#define BUTTON_COUNT   4U
#define DEBOUNCE_MS    15U
#define NOTE_SOUND_MS  450U
#define SONG_BPM       100U
#define SONG_GAP_MS    20U
#define TIMER_CLOCK_HZ 16000000U
#define PWM_PERIOD_TICKS (TIMER_CLOCK_HZ / 500U)
#define PWM_MIN_TICKS  (PWM_PERIOD_TICKS * POT_PWM_MIN_PERCENT / 100U)
#define LED_DUTY_SHIFT (LED_COUNT + 1U)

#if SONG_BPM == 0
#error "SONG_BPM harus lebih besar dari nol"
#endif

static AppMode mode = MODE_NORMAL;
static uint8_t currentLED = 0U;
static uint8_t noteIndex = 0U;
static uint8_t noteSounding = 0U;
static uint32_t lastStep = 0U;
static uint32_t allOnStart = 0U;
static uint32_t noteStart = 0U;
static uint32_t ledInterval = 500U;
static uint32_t buzzerTickHz = 0U;
static uint32_t ledSelection;
static uint32_t ledDuty = PWM_PERIOD_TICKS / 2U;
/* Sampel terakhir untuk STM32CubeMonitor. */
static volatile uint32_t pot_adc_raw;
static volatile uint32_t led_pwm_permille;
/* Satu word menyimpan mask LED dan duty untuk interrupt TIM3. */
static volatile uint32_t ledFrame;

/* Indeks tombol 0..3 diterjemahkan menjadi PB0, PB1, PB10, PB15. */
static const uint8_t buttonPins[BUTTON_COUNT] = {
    0U, 1U, 10U, 15U
};

/* Do, Re, Mi, Fa, Sol, La, Si, Do tinggi untuk tombol 3. */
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

/*
   Cuplikan "Siapkah Kau 'Tuk Jatuh Cinta Lagi" - HIVI!

   Sumber: gambar not angka pengguna.
   Kredit not angka pada gambar: Stephani A.

   Do = G, register dasar G4.
   Birama 4/4, tempo 100 BPM.

   11 birama verse + 6 birama reff = 68 ketuk.
   Durasi pada 100 BPM = 40,8 detik.

   1 unit = 1/4 ketuk, yaitu not 1/16.
   Titik perpanjangan digabung ke durasi nada sebelumnya.

   led = 0 untuk diam.
   led = 1..7 sesuai angka.
   Do tinggi memakai LED 8.
   Nada tinggi lainnya memakai LED sesuai angka nadanya.
*/
enum {
    G_DO = 392,
    G_RE = 440,
    G_MI = 494,
    G_FA = 523,
    G_SOL = 587,
    G_LA = 659,
    G_LA_NAIK = 698,
    G_SI = 740,

    G_DO_T = 784,
    G_RE_T = 880,
    G_MI_T = 988,
    G_FA_T = 1047,
    G_SOL_T = 1175,
    G_LA_T = 1319,
    G_LA_T_NAIK = 1397
};

typedef struct {
    uint16_t frequencyHz;
    uint8_t led;
    uint16_t units;
} SongNote;

static const SongNote song[] = {
    /*
       Format:
       {frekuensi, nomor LED, durasi dalam unit}

       Nada dikelompokkan menurut birama tempat nada mulai.
       Durasi dapat melewati batas birama jika ada titik
       perpanjangan pada awal birama berikutnya.
    */

    /* ================= VERSE 1 ================= */

    /* V1 */
    {0U,0,3}, {G_SOL,5,1}, {G_SOL,5,1}, {G_LA,6,1},
    {G_SI,7,1}, {G_RE_T,2,2}, {G_DO_T,8,2}, {G_SOL,5,2},
    {G_MI,3,2}, {G_FA,4,4},

    /* V2 */
    {G_FA,4,1}, {G_FA,4,1}, {G_SOL,5,1}, {G_LA,6,1},
    {G_MI_T,3,2}, {G_RE_T,2,2}, {G_SI,7,2}, {G_LA,6,2},
    {G_SOL,5,4},

    /* V3 */
    {G_SOL,5,1}, {G_SOL,5,1}, {G_LA,6,1}, {G_SI,7,1},
    {G_RE_T,2,2}, {G_DO_T,8,2}, {G_SOL,5,2}, {G_MI,3,2},
    {G_LA,6,20},

    /* V4: seluruh birama meneruskan nada sebelumnya. */

    /* V5 */
    {G_SOL,5,1}, {G_SOL,5,1}, {G_LA,6,1}, {G_SI,7,1},
    {G_RE_T,2,2}, {G_DO_T,8,2}, {G_DO_T,8,8},

    /* V6 */
    {G_FA,4,1}, {G_FA,4,1}, {G_SOL,5,1}, {G_LA,6,1},
    {G_MI_T,3,2}, {G_RE_T,2,2}, {G_RE_T,2,8},

    /* V7 */
    {G_SOL,5,1}, {G_SOL,5,1}, {G_LA,6,1}, {G_SI,7,1},
    {G_RE_T,2,2}, {G_DO_T,8,2}, {G_SOL,5,2}, {G_MI,3,2},
    {G_FA,4,3},

    /* V8 */
    {G_FA,4,1}, {G_FA,4,2}, {G_SOL,5,2}, {G_LA,6,3},
    {G_SOL,5,1}, {G_RE,2,3}, {G_DO,1,1}, {G_LA,6,6},

    /* V9 */
    {G_DO_T,8,2}, {G_SOL,5,4}, {G_SOL,5,1}, {G_SOL,5,1},
    {G_LA,6,1}, {G_SI,7,1}, {G_RE_T,2,2},

    /* V10 */
    {G_DO_T,8,2}, {G_DO_T,8,3}, {G_RE_T,2,2}, {G_MI_T,3,4},
    {G_DO_T,8,4},

    /* V11 */
    {G_LA,6,16},

    /* ================= REFF 1 ================= */
    /* Hanya tiga baris reff yang terlihat pada gambar. */

    /* R1 */
    {G_MI_T,3,3}, {G_LA,6,1}, {G_LA,6,1}, {G_SI,7,1},
    {G_DO_T,8,1}, {G_MI_T,3,2}, {G_RE_T,2,2}, {G_SI,7,3},
    {G_LA,6,1}, {G_SOL,5,1},

    /* R2 */
    {G_RE_T,2,3}, {G_SOL,5,1}, {G_SOL,5,1}, {G_LA,6,1},
    {G_SI,7,1}, {G_RE_T,2,2}, {G_DO_T,8,2}, {G_SOL,5,2},
    {G_MI,3,2}, {G_FA,4,3},

    /* R3 */
    {G_DO_T,8,1}, {G_DO_T,8,2}, {G_DO_T,8,2}, {G_DO_T,8,3},
    {G_SI,7,1}, {G_DO_T,8,2}, {G_RE_T,2,2}, {G_SI,7,3},

    /* R4 */
    {G_SOL,5,1}, {G_SOL,5,2}, {G_LA,6,2}, {G_LA_NAIK,6,5},
    {G_MI_T,3,1}, {G_RE_T,2,1}, {G_DO_T,8,1}, {G_RE_T,2,1},

    /* R5 */
    {G_MI_T,3,3}, {G_LA,6,1}, {G_LA,6,1}, {G_SI,7,1},
    {G_DO_T,8,1}, {G_MI_T,3,2}, {G_RE_T,2,2}, {G_MI_T,3,2},
    {G_FA_T,4,2}, {G_SOL_T,5,4},

    /* R6 */
    {G_SOL_T,5,1}, {G_SOL_T,5,1}, {G_SOL_T,5,1}, {G_LA_T,6,1},
    {G_LA_T_NAIK,6,2}, {G_LA_T,6,2}, {G_SOL_T,5,2}, {G_FA_T,4,2},
    {G_MI_T,3,1}
};

#define SONG_COUNT ((uint32_t)(sizeof(song) / sizeof(song[0])))

static uint32_t songIndex = 0U;
static uint32_t songStart = 0U;
static uint32_t songUnits = 0U;
static uint32_t songEndMs = 0U;
static uint32_t songOffMs = 0U;
static uint32_t songDurationMs;

/* =====================================================
   GPIO
   ===================================================== */

static void gpioInit(void)
{
    const uint32_t ledFields = 0xFFFFU << 2U;
    const uint32_t buttonFields = (3U << 0U) | (3U << 2U) |
                                  (3U << 20U) | (3U << 30U);

    RCC_AHB1ENR |= 3U; /* GPIOA dan GPIOB. */
    (void)RCC_AHB1ENR;

    GPIOA_BSRR = LED_MASK << 16U;
    GPIOA_OTYPER &= ~LED_MASK;
    GPIOA_OSPEEDR &= ~ledFields;
    GPIOA_PUPDR &= ~(ledFields | 3U);
    GPIOA_MODER = (GPIOA_MODER & ~(ledFields | 3U)) |
                  (0x5555U << 2U) | 3U; /* PA0 analog, PA1-PA8 output. */

    GPIOB_BSRR = BUZZER_PIN << 16U;
    GPIOB_OTYPER &= ~BUZZER_PIN;
    GPIOB_OSPEEDR &= ~BUZZER_MODE_MASK;
    GPIOB_PUPDR = (GPIOB_PUPDR & ~(buttonFields | BUZZER_MODE_MASK)) |
                  (1U << 0U) | (1U << 2U) | (1U << 20U) | (1U << 30U);
    GPIOB_MODER = (GPIOB_MODER & ~(buttonFields | BUZZER_MODE_MASK)) |
                  BUZZER_OUTPUT;
    GPIOB_AFRL = (GPIOB_AFRL & ~(0xFU << 24U)) | (2U << 24U); /* PB6 AF2. */
}

static void showLEDs(uint32_t mask)
{
    ledSelection = mask & LED_MASK;
}

static void showOneLED(uint8_t index)
{
    showLEDs(1U << (index + 1U));
}

/* =====================================================
   TIM2: dasar waktu, tanpa ISR tambahan
   ===================================================== */

static void timerInit(void)
{
    /* Startup F401 memakai keadaan reset RCC, HSI 16 MHz dan APB1 / 1. */
    /* Counter 1 MHz bebas berjalan untuk waktu aplikasi dan I2C OLED. */

    RCC_APB1ENR |= RCC_TIM2;
    (void)RCC_APB1ENR;

    TIM2_CR1 = 0U;
    TIM2_DIER = 0U;
    TIM2_PSC = TIMER_CLOCK_HZ / 1000000U - 1U;
    TIM2_ARR = UINT32_MAX;
    TIM2_EGR = TIM_EGR_UG;
    TIM2_CNT = 0U;
    TIM2_SR = 0U;
    TIM2_CR1 = TIM_CR1_CEN;
}

static uint32_t timeMs(void)
{
    static uint32_t previous = 0U;
    static uint32_t ms = 0U;
    static uint32_t remainder = 0U;

    uint32_t counter = TIM2_CNT;
    uint32_t elapsed = counter - previous;
    previous = counter;

    remainder += elapsed % 1000U;
    ms += elapsed / 1000U + remainder / 1000U;
    remainder %= 1000U;

    return ms;
}

static void ledPwmInit(void)
{
    RCC_APB1ENR |= RCC_TIM3;
    (void)RCC_APB1ENR;

    TIM3_CR1 = TIM_CR1_URS;
    TIM3_DIER = 0U;
    TIM3_CCMR1 = 0U;
    TIM3_PSC = 0U;
    TIM3_ARR = PWM_PERIOD_TICKS - 1U;
    TIM3_EGR = TIM_EGR_UG;
    TIM3_SR = 0U;
    TIM3_DIER = TIM_UPDATE;
    NVIC_ISER0 = 1U << TIM3_IRQ;
    TIM3_CR1 = TIM_CR1_URS | TIM_CR1_CEN;
}

void TIM3_IRQHandler(void)
{
    const uint32_t flags = TIM_UPDATE | TIM_COMPARE_1;
    uint32_t pending = TIM3_SR & TIM3_DIER & flags;
    TIM3_SR = flags & ~pending;

    if (pending & TIM_UPDATE) {
        uint32_t frame = ledFrame;
        uint32_t mask = frame & LED_MASK;
        uint32_t duty = frame >> LED_DUTY_SHIFT;

        if (mask != 0U && duty < PWM_PERIOD_TICKS) {
            TIM3_CCR1 = duty;
            TIM3_SR = TIM_UPDATE;
            TIM3_DIER = TIM_UPDATE | TIM_COMPARE_1;
        } else {
            TIM3_DIER = TIM_UPDATE;
        }
        GPIOA_BSRR = ((LED_MASK & ~mask) << 16U) | mask;
    } else if (pending & TIM_COMPARE_1) {
        GPIOA_BSRR = LED_MASK << 16U;
    }
}

/* =====================================================
   TIM4 CH1: nada buzzer pada PB6
   ===================================================== */

static void buzzerStop(void)
{
    TIM4_CCER &= ~TIM_CCER_CC1E;
    TIM4_CR1 &= ~TIM_CR1_CEN;

    GPIOB_BSRR = BUZZER_PIN << 16U;

    GPIOB_MODER = (GPIOB_MODER & ~BUZZER_MODE_MASK) | BUZZER_OUTPUT;

    noteSounding = 0U;
}

static void buzzerInit(void)
{
    RCC_APB1ENR |= RCC_TIM4;
    (void)RCC_APB1ENR;

    RCC_APB1RSTR |= RCC_TIM4;
    RCC_APB1RSTR &= ~RCC_TIM4;

    uint32_t divider = TIMER_CLOCK_HZ / 1000000U;

    if (divider == 0U) {
        divider = 1U;
    }

    buzzerTickHz = TIMER_CLOCK_HZ / divider;

    TIM4_CR1 = TIM_CR1_ARPE;
    TIM4_DIER = 0U;
    TIM4_PSC = divider - 1U;
    TIM4_ARR = 999U;
    TIM4_CCR1 = 0U;

    TIM4_CCMR1 = (6U << 4U) | TIM_CCMR1_OC1PE;

    TIM4_CCER = 0U;
    TIM4_EGR = TIM_EGR_UG;
    TIM4_SR = 0U;

    buzzerStop();
}

static void buzzerTone(uint16_t frequency)
{
    if (frequency == 0U) {
        buzzerStop();
        return;
    }

    uint32_t period =
        (buzzerTickHz + frequency / 2U) / frequency;

    if (period < 2U) {
        period = 2U;
    }

    if (period > 65536U) {
        period = 65536U;
    }

    TIM4_CCER &= ~TIM_CCER_CC1E;
    TIM4_CR1 &= ~TIM_CR1_CEN;

    GPIOB_MODER = (GPIOB_MODER & ~BUZZER_MODE_MASK) | BUZZER_ALT_FUNCTION;

    TIM4_ARR = period - 1U;
    TIM4_CCR1 = period / 2U;
    TIM4_CNT = 0U;
    TIM4_EGR = TIM_EGR_UG;
    TIM4_SR = 0U;

    TIM4_CCER |= TIM_CCER_CC1E;
    TIM4_CR1 |= TIM_CR1_CEN;

    noteSounding = 1U;
}

/* =====================================================
   Debounce empat tombol
   ===================================================== */

static uint8_t buttonPressed(uint8_t index, uint32_t now)
{
    static uint8_t rawLast[BUTTON_COUNT] = {
        1U, 1U, 1U, 1U
    };

    static uint8_t stable[BUTTON_COUNT] = {
        1U, 1U, 1U, 1U
    };

    static uint32_t changed[BUTTON_COUNT] = {
        0U, 0U, 0U, 0U
    };

    uint8_t raw =
        (GPIOB_IDR & (1U << buttonPins[index])) ? 1U : 0U;

    if (raw != rawLast[index]) {
        rawLast[index] = raw;
        changed[index] = now;
    }

    if (raw != stable[index] &&
        now - changed[index] >= DEBOUNCE_MS) {

        stable[index] = raw;
        return raw == 0U;
    }

    return 0U;
}

/* =====================================================
   ADC: potensiometer PA0
   ===================================================== */

static uint8_t adcReady = 0U;
static uint8_t adcBusy = 0U;
static uint32_t adcStart = 0U;

static void adcInit(void)
{
    RCC_APB2ENR |= 1U << 8U; /* ADC1EN pada F401. */
    (void)RCC_APB2ENR;

    ADC_CCR = 1U << 16U; /* PCLK2 / 4. */
    ADC1_CR1 = 0U;       /* 12 bit, satu konversi. */
    ADC1_SMPR2 = 7U;     /* 480 cycles pada channel 0. */
    ADC1_SQR1 = 0U;
    ADC1_SQR2 = 0U;
    ADC1_SQR3 = 0U;
    ADC1_CR2 = ADC_ADON;

    adcReady = 1U;
}

static void updatePot(uint32_t now)
{
    if (!adcReady) {
        return;
    }

    if (adcBusy) {
        if (ADC1_SR & ADC_EOC) {
            uint32_t value = ADC1_DR & POT_ADC_MAX;
            pot_adc_raw = value;

            ledInterval = 100U + value * 900U / POT_ADC_MAX;
            ledDuty = PWM_MIN_TICKS +
                (value * (PWM_PERIOD_TICKS - PWM_MIN_TICKS) + POT_ADC_MAX / 2U) /
                POT_ADC_MAX;

            adcBusy = 0U;
        } else if (now - adcStart >= 10U) {
            adcBusy = 0U;
        }
    }

    if (!adcBusy && now - adcStart >= 20U) {
        adcStart = now;
        adcBusy = 1U;

        ADC1_SR = 0U;
        ADC1_CR2 = ADC_ADON | ADC_SWSTART;
    }
}

/* =====================================================
   Mode normal dan melodi tombol 3
   ===================================================== */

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

    /* 450 ms bunyi + 50 ms jeda per nada. */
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

/* =====================================================
   Lagu tombol 4
   Tenggat dihitung dari awal lagu.
   ===================================================== */

static uint32_t songUnitsToMs(uint32_t units)
{
    /*
       1 ketuk = 60000 / BPM ms.
       1 unit  = 1/4 ketuk.
    */
    return (units * 15000U + SONG_BPM / 2U) / SONG_BPM;
}

static void scheduleSongNote(void)
{
    uint32_t begin = songUnitsToMs(songUnits);

    songUnits += song[songIndex].units;
    songEndMs = songUnitsToMs(songUnits);

    uint32_t duration = songEndMs - begin;

    /*
       Jeda artikulasi termasuk dalam ketukan.
       Maksimum 20 ms.
    */
    uint32_t gap = duration / 10U;

    if (gap > SONG_GAP_MS) {
        gap = SONG_GAP_MS;
    }

    songOffMs = songEndMs - gap;
}

static void outputSongNote(uint32_t elapsed)
{
    const SongNote *note = &song[songIndex];

    if (note->frequencyHz == 0U || note->led == 0U) {
        buzzerStop();
        showLEDs(0U);
    } else {
        showOneLED((uint8_t)(note->led - 1U));

        if (elapsed < songOffMs) {
            buzzerTone(note->frequencyHz);
        } else {
            buzzerStop();
        }
    }
}

static void startSong(uint32_t now)
{
    buzzerStop();

    mode = MODE_SONG;
    songStart = now;
    songIndex = 0U;
    songUnits = 0U;

    uint32_t totalUnits = 0U;
    for (uint32_t i = 0U; i < SONG_COUNT; ++i) {
        totalUnits += song[i].units;
    }
    songDurationMs = songUnitsToMs(totalUnits);

    scheduleSongNote();
    outputSongNote(0U);
}

static void updateSong(uint32_t now)
{
    uint32_t elapsed = now - songStart;
    uint8_t changed = 0U;

    /*
       Jika loop terlambat, pilih posisi lagu
       yang masih aktif pada waktu sekarang.
    */
    while (elapsed >= songEndMs) {
        ++songIndex;

        if (songIndex >= SONG_COUNT) {
            resetSequence(now);
            return;
        }

        scheduleSongNote();
        changed = 1U;
    }

    if (changed) {
        outputSongNote(elapsed);
    }

    if (noteSounding && elapsed >= songOffMs) {
        buzzerStop();
    }
}

/* =====================================================
   Pengaturan seluruh mode
   ===================================================== */

static void updateSystem(
    uint32_t now,
    uint8_t reset,
    uint8_t allOn,
    uint8_t melody,
    uint8_t playSong
)
{
    /*
       Mode khusus diselesaikan dahulu.
       Tekanan tombol tambahan diabaikan.
    */

    if (mode == MODE_ALL_ON) {
        if (now - allOnStart >= ALL_ON_MS) {
            resetSequence(now);
        }

        return;
    }

    if (mode == MODE_MELODY) {
        updateMelody(now);
        return;
    }

    if (mode == MODE_SONG) {
        updateSong(now);
        return;
    }

    /* Tombol 2: semua LED selama 5 detik. */
    if (allOn) {
        mode = MODE_ALL_ON;
        allOnStart = now;

        buzzerStop();
        showLEDs(LED_MASK);

        return;
    }

    /* Tombol 1: reset urutan normal. */
    if (reset) {
        resetSequence(now);
        return;
    }

    /* Tombol 3: Do-Re-Mi. */
    if (melody) {
        mode = MODE_MELODY;
        noteIndex = 0U;

        playCurrentNote(now);
        return;
    }

    /* Tombol 4: cuplikan lagu HIVI. */
    if (playSong) {
        startSong(now);
        return;
    }

    /* Mode normal: LED 1 sampai 8 berulang. */
    if (now - lastStep >= ledInterval) {
        currentLED = (currentLED + 1U) % LED_COUNT;
        lastStep = now;

        showOneLED(currentLED);
    }
}

static void updateOled(uint32_t now, uint32_t duty)
{
    uint32_t pwmPermille = (duty * 1000U + PWM_PERIOD_TICKS / 2U) / PWM_PERIOD_TICKS;
    led_pwm_permille = pwmPermille;

    OledView view = {
        .mode = mode,
        .interval_ms = (uint16_t)ledInterval,
        .led_index = currentLED,
        .pwm_permille = (uint16_t)pwmPermille,
        .note_sounding = noteSounding != 0U
    };

    switch (mode) {
    case MODE_ALL_ON:
        view.elapsed_ms = now - allOnStart;
        break;
    case MODE_MELODY:
        view.elapsed_ms = now - noteStart;
        view.note_index = noteIndex;
        view.note_count = LED_COUNT;
        view.note_hz = noteHz[noteIndex];
        view.pitch = noteIndex;
        break;
    case MODE_SONG: {
        const SongNote *note = &song[songIndex];
        view.elapsed_ms = now - songStart;
        view.duration_ms = songDurationMs;
        view.note_index = (uint8_t)songIndex;
        view.note_count = (uint8_t)SONG_COUNT;
        view.note_hz = note->frequencyHz;
        view.pitch = note->led > 0U && note->led < LED_COUNT ? note->led - 1U : 0U;
        view.upper_octave = note->frequencyHz >= G_DO_T;
        view.note_raised = note->frequencyHz == G_LA_NAIK || note->frequencyHz == G_LA_T_NAIK;
        break;
    }
    case MODE_NORMAL:
        break;
    }

    oledUpdate(now, &view);
}

/* =====================================================
   Satu-satunya main()
   ===================================================== */

extern const uint32_t g_pfnVectors[];

int main(void)
{
    SCB_VTOR = (uint32_t)(uintptr_t)g_pfnVectors;
    gpioInit();
    timerInit();
    buzzerInit();
    adcInit();
    oledInit();

    resetSequence(timeMs());
    ledPwmInit();
    __asm volatile ("dsb\n\tisb\n\tcpsie i" ::: "memory");

    while (1) {
        uint32_t now = timeMs();

        uint8_t reset =
            buttonPressed(0U, now);     /* PB0 */

        uint8_t allOn =
            buttonPressed(1U, now);     /* PB1 */

        uint8_t melody =
            buttonPressed(2U, now);     /* PB10 */

        uint8_t playSong =
            buttonPressed(3U, now);     /* PB15 */

        updateSystem(
            now,
            reset,
            allOn,
            melody,
            playSong
        );

        updatePot(now);

        uint32_t duty = mode == MODE_NORMAL ? ledDuty : PWM_PERIOD_TICKS;
        ledFrame = (duty << LED_DUTY_SHIFT) | ledSelection;
        updateOled(now, duty);
    }
}