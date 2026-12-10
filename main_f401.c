#include <stdbool.h>
#include <stdint.h>

#include "potentiometer.h"

/* Set to 1 for LEDs that turn on when their GPIO is LOW. */
#define LED_ACTIVE_LOW 0

enum {
    LED_COUNT = 8,
    ALL_LEDS = (1u << LED_COUNT) - 1u,
    ALL_ON_MS = 5000,
    DEBOUNCE_MS = 25,
    FAST_STEP_MS = 50,
    SPEED_RANGE_DOUBLINGS = 4,
    STEP_PHASE_FULL = 4000000,
    ADC_FILTER_SCALE = 256,
    ADC_FILTER_MAX = POT_ADC_MAX * ADC_FILTER_SCALE,
    ADC_FILTER_DIVISOR = 16,
    PWM_PERIOD_MS = 2,
    PWM_PERIOD_TICKS = PWM_PERIOD_MS * 16000, /* TIM2 runs at the 16 MHz HSI clock. */
    PWM_MIN_TICKS = PWM_PERIOD_TICKS * POT_PWM_MIN_PERCENT / 100
};

typedef struct {
    bool raw_pressed;
    bool stable_pressed;
    uint32_t changed_at;
} Button;

typedef struct {
    bool running;
    bool all_on;
    uint8_t led;
    uint32_t last_update_at;
    uint32_t step_phase;
    uint32_t all_on_since;
} PingPong;

static bool button_pressed(Button *button, bool pressed, uint32_t now)
{
    if (pressed != button->raw_pressed) {
        button->raw_pressed = pressed;
        button->changed_at = now;
    }
    if (pressed != button->stable_pressed && now - button->changed_at >= DEBOUNCE_MS) {
        button->stable_pressed = pressed;
        return pressed;
    }
    return false;
}

static int32_t filter_adc(int32_t filtered, uint32_t sample)
{
    const int32_t target = (int32_t)(sample * ADC_FILTER_SCALE);
    const int32_t correction = (target - filtered) / ADC_FILTER_DIVISOR;

    /* Settle exactly to the sample once the error is below a fraction of a count. */
    return correction == 0 ? target : filtered + correction;
}

static uint32_t interpolate(uint32_t start, uint32_t end, uint32_t position)
{
    /* position spans 0 to ADC_FILTER_MAX, including fractional ADC counts. */
    uint64_t scaled = (uint64_t)(end - start) * position;
    return start + (uint32_t)((scaled + ADC_FILTER_MAX / 2u) / ADC_FILTER_MAX);
}

static uint32_t step_interval_us(uint32_t adc_position)
{
    /* Double the step duration across each quarter of the travel towards GND. */
    uint32_t position = (ADC_FILTER_MAX - adc_position) * SPEED_RANGE_DOUBLINGS;
    uint32_t base_us = (FAST_STEP_MS * 1000u) << (position / ADC_FILTER_MAX);
    return interpolate(base_us, base_us * 2u, position % ADC_FILTER_MAX);
}

static uint32_t pwm_on_ticks(uint32_t adc_position)
{
    return interpolate(PWM_MIN_TICKS, PWM_PERIOD_TICKS, adc_position);
}

static uint8_t ping_pong_update(PingPong *pattern, uint32_t now, uint32_t step_us,
                                bool restart_pressed, bool all_pressed)
{
    if (restart_pressed) {
        pattern->running = true;
        pattern->led = 0;
        pattern->last_update_at = now;
        pattern->step_phase = 0u;
    }

    if (pattern->all_on) {
        if (now - pattern->all_on_since < ALL_ON_MS) {
            return ALL_LEDS;
        }
        pattern->all_on = false;
        pattern->running = true;
        pattern->last_update_at = now;
        pattern->step_phase = 0u;
    } else if (all_pressed) {
        pattern->all_on = true;
        pattern->all_on_since = now;
        return ALL_LEDS;
    }
    if (!pattern->running) {
        return 0u;
    }

    uint32_t elapsed_ms = now - pattern->last_update_at;
    pattern->last_update_at = now;

    /* Apply the new speed to future progress without discarding the current step. */
    uint64_t phase = pattern->step_phase +
                     ((uint64_t)elapsed_ms * 1000u * STEP_PHASE_FULL + step_us / 2u) / step_us;
    if (phase >= STEP_PHASE_FULL) {
        pattern->led = (pattern->led + 1u) % LED_COUNT;
        phase %= STEP_PHASE_FULL;
    }
    pattern->step_phase = (uint32_t)phase;
    return (uint8_t)(1u << pattern->led);
}

#define REG32(address) (*(volatile uint32_t *)(address))
#define RCC_AHB1ENR REG32(0x40023830u)
#define RCC_APB1ENR REG32(0x40023840u)
#define RCC_APB2ENR REG32(0x40023844u)
#define GPIOA_MODER REG32(0x40020000u)
#define GPIOA_PUPDR REG32(0x4002000Cu)
#define GPIOA_IDR   REG32(0x40020010u)
#define GPIOA_BSRR  REG32(0x40020018u)
#define GPIOB_MODER REG32(0x40020400u)
#define GPIOB_PUPDR REG32(0x4002040Cu)
#define GPIOB_BSRR  REG32(0x40020418u)
#define ADC1_SR    REG32(0x40012000u)
#define ADC1_CR1   REG32(0x40012004u)
#define ADC1_CR2   REG32(0x40012008u)
#define ADC1_SMPR2 REG32(0x40012010u)
#define ADC1_SQR1  REG32(0x4001202Cu)
#define ADC1_SQR3  REG32(0x40012034u)
#define ADC1_DR    REG32(0x4001204Cu)
#define ADC_CCR    REG32(0x40012304u)
#define TIM2_CR1   REG32(0x40000000u)
#define TIM2_DIER  REG32(0x4000000Cu)
#define TIM2_SR    REG32(0x40000010u)
#define TIM2_EGR   REG32(0x40000014u)
#define TIM2_CCMR1 REG32(0x40000018u)
#define TIM2_PSC   REG32(0x40000028u)
#define TIM2_ARR   REG32(0x4000002Cu)
#define TIM2_CCR1  REG32(0x40000034u)
#define NVIC_ISER0 REG32(0xE000E100u)
#define SCB_VTOR   REG32(0xE000ED08u)

enum {
    RESTART_PIN = 1u << 1,
    ALL_ON_PIN = 1u << 2,
    LED_PINS_A = 0x1Fu << 3,
    LED_PINS_B = 0x3u | (1u << 10),
    ADC_EOC = 1u << 1,
    ADC_ADON = 1u,
    ADC_SWSTART = 1u << 30,
    TIM_COUNTER_ENABLE = 1u,
    TIM_OVERFLOW_ONLY = 1u << 2,
    TIM_GENERATE_UPDATE = 1u,
    TIM_UPDATE = 1u,       /* UIF in SR, UIE in DIER */
    TIM_COMPARE_1 = 1u << 1, /* CC1IF in SR, CC1IE in DIER */
    TIM2_IRQ = 28
};

static volatile uint32_t uptime_ms;
/* Latest PA0 reading for the debugger, without touching ADC1_DR while running. */
static volatile uint32_t pot_adc_raw;
/* One aligned write publishes both the LED mask and its duty to the ISR. */
static volatile uint32_t pwm_frame;

static void leds_write(uint8_t leds)
{
    /* LED mask bits 0–4 map to PA3–PA7, bits 5–6 to PB0–PB1, bit 7 to PB10. */
    uint32_t high_a = ((uint32_t)leds & 0x1Fu) << 3;
    uint32_t high_b = (((uint32_t)leds >> 5) & 0x3u) |
                      (((uint32_t)leds & (1u << 7)) << 3);

    if (LED_ACTIVE_LOW) {
        high_a ^= LED_PINS_A;
        high_b ^= LED_PINS_B;
    }
    GPIOA_BSRR = ((LED_PINS_A & ~high_a) << 16) | high_a;
    GPIOB_BSRR = ((LED_PINS_B & ~high_b) << 16) | high_b;
}

void TIM2_IRQHandler(void)
{
    const uint32_t irq_flags = TIM_UPDATE | TIM_COMPARE_1;
    uint32_t pending = TIM2_SR & TIM2_DIER & irq_flags;
    TIM2_SR = irq_flags & ~pending; /* Writing zero clears an event flag. */

    if ((pending & TIM_UPDATE) != 0u) {
        uptime_ms += PWM_PERIOD_MS;
        uint32_t frame = pwm_frame;
        uint8_t leds = (uint8_t)(frame & ALL_LEDS);
        uint32_t on_ticks = frame >> LED_COUNT;

        if (leds != 0u && on_ticks < PWM_PERIOD_TICKS) {
            TIM2_CCR1 = on_ticks;
            TIM2_SR = TIM_UPDATE; /* Clear any compare left from a disabled period. */
            TIM2_DIER = TIM_UPDATE | TIM_COMPARE_1;
        } else {
            TIM2_DIER = TIM_UPDATE;
        }
        leds_write(leds);
    } else if ((pending & TIM_COMPARE_1) != 0u) {
        leds_write(0u);
    }
}

static void gpio_init(void)
{
    const uint32_t analog_and_buttons = 0x3Fu;  /* PA0–PA2 mode/pull fields */
    const uint32_t led_fields_a = 0x3FFu << 6;  /* PA3–PA7 */
    const uint32_t led_fields_b = 0xFu | (3u << 20); /* PB0–PB1 and PB10 */

    RCC_AHB1ENR |= 3u; /* GPIOA and GPIOB */
    (void)RCC_AHB1ENR;

    leds_write(0u);
    GPIOA_PUPDR = (GPIOA_PUPDR & ~(analog_and_buttons | led_fields_a)) |
                  (1u << 2) | (1u << 4); /* Pull-ups on PA1 and PA2 */
    GPIOB_PUPDR &= ~led_fields_b;
    /* GPIO outputs use the reset-default push-pull type and low speed. */
    GPIOA_MODER = (GPIOA_MODER & ~(analog_and_buttons | led_fields_a)) |
                  (0x155u << 6) | 3u; /* PA0 analog, PA1/PA2 inputs */
    GPIOB_MODER = (GPIOB_MODER & ~led_fields_b) | 0x5u | (1u << 20);
}

static void adc_init(void)
{
    RCC_APB2ENR |= 1u << 8; /* ADC1 */
    (void)RCC_APB2ENR;

    ADC_CCR = 1u << 16; /* PCLK2 / 4 = 4 MHz at the reset-default HSI clock */
    ADC1_CR1 = 0u;      /* 12-bit resolution */
    ADC1_SMPR2 = 7u;    /* Channel 0, 480 sample cycles */
    ADC1_SQR1 = 0u;     /* One conversion per sequence */
    ADC1_SQR3 = 0u;     /* First channel: ADC1_IN0 on PA0 */
    ADC1_CR2 = ADC_ADON;
}

static void pwm_init(void)
{
    RCC_APB1ENR |= 1u; /* TIM2 */
    (void)RCC_APB1ENR;

    TIM2_CR1 = TIM_OVERFLOW_ONLY;
    TIM2_CCMR1 = 0u; /* Channel 1 compares immediately without driving a pin. */
    TIM2_PSC = 0u; /* Use the full timer resolution for changes in PWM duty. */
    TIM2_ARR = PWM_PERIOD_TICKS - 1u;
    TIM2_EGR = TIM_GENERATE_UPDATE;
    TIM2_SR = 0u;
    TIM2_DIER = TIM_UPDATE;
    NVIC_ISER0 = 1u << TIM2_IRQ;
    TIM2_CR1 = TIM_OVERFLOW_ONLY | TIM_COUNTER_ENABLE;
}

int main(void)
{
    Button restart = {0};
    Button show_all = {0};
    PingPong pattern = {0};
    int32_t filtered_adc = 0;
    bool have_adc = false;
    uint32_t last_tick = 0u;

    gpio_init();
    adc_init();
    SCB_VTOR = 0x08000000u;
    pwm_init();
    __asm volatile ("dsb\n\tisb\n\tcpsie i" ::: "memory");

    for (;;) {
        uint32_t now = uptime_ms;
        if (now == last_tick) {
            __asm volatile ("wfi");
            continue;
        }
        last_tick = now;

        /* Start one conversion per tick and consume its result on the next tick. */
        if ((ADC1_SR & ADC_EOC) != 0u) {
            uint32_t sample = ADC1_DR & POT_ADC_MAX;
            pot_adc_raw = sample;
            filtered_adc = have_adc ? filter_adc(filtered_adc, sample) :
                                      (int32_t)(sample * ADC_FILTER_SCALE);
            have_adc = true;
        }
        ADC1_CR2 |= ADC_SWSTART;
        uint32_t adc_position = (uint32_t)filtered_adc;

        uint32_t inputs = GPIOA_IDR;
        bool restart_pressed = button_pressed(&restart, (inputs & RESTART_PIN) == 0u, now);
        bool all_pressed = button_pressed(&show_all, (inputs & ALL_ON_PIN) == 0u, now);
        uint8_t leds = ping_pong_update(&pattern, now, step_interval_us(adc_position),
                                       restart_pressed, all_pressed);
        uint32_t on_ticks = leds == ALL_LEDS ? PWM_PERIOD_TICKS : pwm_on_ticks(adc_position);
        pwm_frame = (on_ticks << LED_COUNT) | leds;
    }
}
