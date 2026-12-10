#include "oled_ui.h"

#define REG32(address) (*(volatile uint32_t *)(address))
#define GPIOA_MODER REG32(0x40020000U)
#define GPIOA_OTYPER REG32(0x40020004U)
#define GPIOA_OSPEEDR REG32(0x40020008U)
#define GPIOA_PUPDR REG32(0x4002000CU)
#define GPIOA_IDR REG32(0x40020010U)
#define GPIOA_BSRR REG32(0x40020018U)
#define TIM2_CNT REG32(0x40000024U)

enum {
    SCL = 1U << 10U,
    SDA = 1U << 11U,
    WIDTH = 128,
    HEIGHT = 64,
    FRAME_BYTES = WIDTH * HEIGHT / 8,
    CHUNK_BYTES = 32U,
    FRAME_MS = 90U,
    I2C_DELAY_US = 5U,
    I2C_CLOCK_TIMEOUT_US = 60U
};

static uint8_t pixels[FRAME_BYTES];
static uint8_t address;
static uint16_t offset = FRAME_BYTES;
static uint32_t last_probe;
static uint32_t probe_interval = 100U;
static uint32_t last_frame;
static AppMode drawn_mode;
static uint8_t drawn_note;
static bool oled_online;
static volatile uint32_t oled_frame_count;
static bool screen_on;

static void delayUs(uint32_t duration)
{
    uint32_t start = TIM2_CNT;
    while (TIM2_CNT - start < duration) {
    }
}

static void lineLow(uint32_t pin)
{
    GPIOA_BSRR = pin << 16U;
}

static void lineRelease(uint32_t pin)
{
    GPIOA_BSRR = pin;
}

static bool clockHigh(void)
{
    lineRelease(SCL);
    uint32_t start = TIM2_CNT;
    while ((GPIOA_IDR & SCL) == 0U) {
        if (TIM2_CNT - start >= I2C_CLOCK_TIMEOUT_US) {
            return false;
        }
    }
    return true;
}

static bool i2cStart(void)
{
    lineRelease(SDA);
    if (!clockHigh()) {
        return false;
    }
    delayUs(I2C_DELAY_US);
    if ((GPIOA_IDR & SDA) == 0U) {
        return false;
    }
    lineLow(SDA);
    delayUs(I2C_DELAY_US);
    lineLow(SCL);
    return true;
}

static bool i2cStop(void)
{
    lineLow(SCL);
    lineLow(SDA);
    delayUs(I2C_DELAY_US);
    bool ok = clockHigh();
    delayUs(I2C_DELAY_US);
    lineRelease(SDA);
    delayUs(I2C_DELAY_US);
    return ok && (GPIOA_IDR & SDA) != 0U;
}

static bool i2cRecover(void)
{
    lineRelease(SDA);
    if (!clockHigh()) {
        return false;
    }
    delayUs(I2C_DELAY_US);
    if (GPIOA_IDR & SDA) {
        return true;
    }

    /* Lepaskan perangkat yang tertinggal di tengah transfer I2C. */
    for (unsigned pulse = 0U; pulse < 9U; ++pulse) {
        lineLow(SCL);
        delayUs(I2C_DELAY_US);
        if (!clockHigh()) {
            return false;
        }
        delayUs(I2C_DELAY_US);
        if (GPIOA_IDR & SDA) {
            return i2cStop();
        }
    }
    return false;
}

static bool i2cByte(uint8_t value)
{
    for (uint8_t mask = 0x80U; mask != 0U; mask >>= 1U) {
        if (value & mask) {
            lineRelease(SDA);
        } else {
            lineLow(SDA);
        }
        delayUs(I2C_DELAY_US);
        if (!clockHigh()) {
            return false;
        }
        delayUs(I2C_DELAY_US);
        lineLow(SCL);
    }

    lineRelease(SDA);
    delayUs(I2C_DELAY_US);
    if (!clockHigh()) {
        return false;
    }
    delayUs(I2C_DELAY_US);
    bool acknowledged = (GPIOA_IDR & SDA) == 0U;
    lineLow(SCL);
    return acknowledged;
}

static bool oledWrite(uint8_t control, const uint8_t *data, unsigned length)
{
    if (!i2cStart() || !i2cByte((uint8_t)(address << 1U)) || !i2cByte(control)) {
        (void)i2cStop();
        return false;
    }
    for (unsigned i = 0; i < length; ++i) {
        if (!i2cByte(data[i])) {
            (void)i2cStop();
            return false;
        }
    }
    return i2cStop();
}

void oledInit(void)
{
    const uint32_t fields = (3U << 20U) | (3U << 22U);
    const uint32_t outputs = (1U << 20U) | (1U << 22U);
    lineRelease(SCL | SDA);
    GPIOA_OTYPER |= SCL | SDA;
    GPIOA_OSPEEDR &= ~fields;
    GPIOA_PUPDR = (GPIOA_PUPDR & ~fields) | outputs;
    GPIOA_MODER = (GPIOA_MODER & ~fields) | outputs;
}

static bool oledConnect(void)
{
    static const uint8_t init[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
        0x8D, 0x14, 0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12,
        0x81, 0x7F, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0x2E
    };
    if (!i2cRecover()) {
        return false;
    }
    address = 0x3CU;
    if (oledWrite(0x00U, init, sizeof(init))) {
        return true;
    }
    address = 0x3DU;
    return oledWrite(0x00U, init, sizeof(init));
}

/* Font 5x7. Setiap byte adalah satu kolom. */
static const uint8_t glyphs['Z' - ' ' + 1][5] = {
    ['#' - ' '] = {0x14, 0x7F, 0x14, 0x7F, 0x14},
    ['%' - ' '] = {0x23, 0x13, 0x08, 0x64, 0x62},
    ['+' - ' '] = {0x08, 0x08, 0x3E, 0x08, 0x08},
    ['.' - ' '] = {0, 0x60, 0x60, 0, 0},
    ['/' - ' '] = {0x20, 0x10, 0x08, 0x04, 0x02},
    ['0' - ' '] = {0x3E, 0x51, 0x49, 0x45, 0x3E},
    ['1' - ' '] = {0, 0x42, 0x7F, 0x40, 0},
    ['2' - ' '] = {0x42, 0x61, 0x51, 0x49, 0x46},
    ['3' - ' '] = {0x21, 0x41, 0x45, 0x4B, 0x31},
    ['4' - ' '] = {0x18, 0x14, 0x12, 0x7F, 0x10},
    ['5' - ' '] = {0x27, 0x45, 0x45, 0x45, 0x39},
    ['6' - ' '] = {0x3C, 0x4A, 0x49, 0x49, 0x30},
    ['7' - ' '] = {0x01, 0x71, 0x09, 0x05, 0x03},
    ['8' - ' '] = {0x36, 0x49, 0x49, 0x49, 0x36},
    ['9' - ' '] = {0x06, 0x49, 0x49, 0x29, 0x1E},
    ['A' - ' '] = {0x7E, 0x11, 0x11, 0x11, 0x7E},
    ['D' - ' '] = {0x7F, 0x41, 0x41, 0x22, 0x1C},
    ['E' - ' '] = {0x7F, 0x49, 0x49, 0x49, 0x41},
    ['F' - ' '] = {0x7F, 0x09, 0x09, 0x09, 0x01},
    ['G' - ' '] = {0x3E, 0x41, 0x49, 0x49, 0x7A},
    ['H' - ' '] = {0x7F, 0x08, 0x08, 0x08, 0x7F},
    ['I' - ' '] = {0, 0x41, 0x7F, 0x41, 0},
    ['J' - ' '] = {0x20, 0x40, 0x41, 0x3F, 0x01},
    ['K' - ' '] = {0x7F, 0x08, 0x14, 0x22, 0x41},
    ['L' - ' '] = {0x7F, 0x40, 0x40, 0x40, 0x40},
    ['M' - ' '] = {0x7F, 0x02, 0x04, 0x02, 0x7F},
    ['N' - ' '] = {0x7F, 0x04, 0x08, 0x10, 0x7F},
    ['O' - ' '] = {0x3E, 0x41, 0x41, 0x41, 0x3E},
    ['P' - ' '] = {0x7F, 0x09, 0x09, 0x09, 0x06},
    ['R' - ' '] = {0x7F, 0x09, 0x19, 0x29, 0x46},
    ['S' - ' '] = {0x46, 0x49, 0x49, 0x49, 0x31},
    ['T' - ' '] = {0x01, 0x01, 0x7F, 0x01, 0x01},
    ['U' - ' '] = {0x3F, 0x40, 0x40, 0x40, 0x3F},
    ['V' - ' '] = {0x1F, 0x20, 0x40, 0x20, 0x1F},
    ['W' - ' '] = {0x7F, 0x20, 0x18, 0x20, 0x7F},
    ['Z' - ' '] = {0x61, 0x51, 0x49, 0x45, 0x43}
};

static void pixel(int x, int y)
{
    if ((unsigned)x < WIDTH && (unsigned)y < HEIGHT) {
        pixels[y / 8 * WIDTH + x] |= (uint8_t)(1U << (y % 8));
    }
}

static void fill(int x, int y, int w, int h)
{
    for (int row = 0; row < h; ++row) {
        for (int col = 0; col < w; ++col) {
            pixel(x + col, y + row);
        }
    }
}

static void outline(int x, int y, int w, int h)
{
    fill(x, y, w, 1);
    fill(x, y + h - 1, w, 1);
    fill(x, y + 1, 1, h - 2);
    fill(x + w - 1, y + 1, 1, h - 2);
}

static int character(int x, int y, char symbol, int scale)
{
    if (symbol >= ' ' && symbol <= 'Z') {
        for (int col = 0; col < 5; ++col) {
            uint8_t bits = glyphs[symbol - ' '][col];
            for (int row = 0; row < 7; ++row) {
                if (bits & (1U << row)) {
                    fill(x + col * scale, y + row * scale, scale, scale);
                }
            }
        }
    }
    return x + 6 * scale;
}

static int text(int x, int y, const char *label, int scale)
{
    while (*label) {
        x = character(x, y, *label++, scale);
    }
    return x;
}

static int number(int x, int y, unsigned value, int scale)
{
    char digits[10];
    unsigned count = 0;
    do {
        digits[count++] = (char)('0' + value % 10U);
        value /= 10U;
    } while (value);
    while (count) {
        x = character(x, y, digits[--count], scale);
    }
    return x;
}

static void bar(int y, unsigned width)
{
    outline(5, y, 118, 11);
    fill(7, y + 2, (int)width, 7);
}

static void normalScreen(const OledView *view)
{
    text(5, 4, "PING PONG", 1);
    text(number(106, 4, view->led_index + 1U, 1), 4, "/8", 1);
    fill(5, 15, 118, 1);
    for (unsigned i = 0; i < LED_COUNT; ++i) {
        int x = 5 + (int)i * 15;
        outline(x, 22, 13, 11);
        if (i == view->led_index) {
            fill(x + 2, 24, 9, 7);
        }
    }
    text(5, 41, "PWM", 1);
    int pwm_x = number(29, 41, view->pwm_permille / 10U, 1);
    pwm_x = character(pwm_x, 41, '.', 1);
    text(number(pwm_x, 41, view->pwm_permille % 10U, 1), 41, "%", 1);
    text(number(84, 41, view->interval_ms, 1), 41, "MS", 1);
    bar(51, view->pwm_permille * 114U / 1000U);
}

static void sparkle(int x, int y, int radius)
{
    fill(x - radius, y, 2 * radius + 1, 1);
    fill(x, y - radius, 1, 2 * radius + 1);
}

static void countdownScreen(const OledView *view)
{
    uint32_t remaining = view->elapsed_ms < ALL_ON_MS ? ALL_ON_MS - view->elapsed_ms : 0U;
    unsigned tenths = (remaining + 99U) / 100U;
    text(37, 4, "SEMUA LED", 1);
    number(25, 18, tenths / 10U, 4);
    character(53, 24, '.', 3);
    number(69, 18, tenths % 10U, 4);
    text(100, 33, "S", 1);
    sparkle(14, 30, (int)(tenths % 3U) + 1);
    sparkle(113, 24, (int)((tenths + 1U) % 3U) + 1);
    bar(51, remaining * 114U / ALL_ON_MS);
}

static void melodyScreen(const OledView *view)
{
    static const char *const names[LED_COUNT] = {"DO", "RE", "MI", "FA", "SOL", "LA", "SI", "DO+"};
    text(5, 4, view->mode == MODE_SONG ? "HIVI" : "MELODI", 1);
    unsigned current = view->note_index + 1U;
    unsigned total = view->note_count;
    int slots = 3 + (current >= 10U) + (current >= 100U) +
                    (total >= 10U) + (total >= 100U);
    int progress = number(WIDTH - 5 - slots * 6, 4, current, 1);
    progress = character(progress, 4, '/', 1);
    number(progress, 4, total, 1);
    if (view->note_hz == 0U) {
        text(6, 19, "JEDA", 2);
    } else {
        int note_x = text(6, 19, names[view->pitch], 2);
        if (view->note_raised) {
            note_x = character(note_x, 19, '#', 2);
        }
        if (view->upper_octave) {
            character(note_x, 19, '+', 2);
        }
        text(number(6, 37, view->note_hz, 1), 37, " HZ", 1);
    }

    /* Wajah ikut melompat dan membuka mulut selama nada berbunyi. */
    unsigned beat = (view->elapsed_ms / 80U) % 4U;
    int y = 24 - (int)(view->note_sounding ? beat : 0U);
    outline(83, y, 27, 21);
    outline(87, y - 7, 5, 8);
    outline(101, y - 7, 5, 8);
    int eyes = beat == 3U ? 1 : 3;
    fill(89, y + 6, 2, eyes);
    fill(102, y + 6, 2, eyes);
    if (view->note_sounding) {
        outline(94, y + 12, 5, 5);
        sparkle(117, y + 5, (int)(beat % 3U) + 1);
        sparkle(76, y + 13, 2);
    } else {
        fill(94, y + 13, 5, 1);
    }

    if (view->mode == MODE_SONG) {
        uint32_t elapsed = view->elapsed_ms < view->duration_ms
            ? view->elapsed_ms : view->duration_ms;
        bar(51, elapsed * 114U / view->duration_ms);
        return;
    }

    for (unsigned i = 0; i < LED_COUNT; ++i) {
        int x = 5 + (int)i * 15;
        outline(x, 50, 13, 12);
        if (i == view->note_index) {
            fill(x + 2, 52, 9, 8);
        }
    }
}

static void render(const OledView *view)
{
    for (unsigned i = 0; i < FRAME_BYTES; ++i) {
        pixels[i] = 0U;
    }
    switch (view->mode) {
    case MODE_ALL_ON:
        countdownScreen(view);
        break;
    case MODE_MELODY:
    case MODE_SONG:
        melodyScreen(view);
        break;
    default:
        normalScreen(view);
        break;
    }
}

void oledUpdate(uint32_t now, const OledView *view)
{
    if (!oled_online) {
        if (now - last_probe < probe_interval) {
            return;
        }
        last_probe = now;
        probe_interval = 1000U;
        oled_online = oledConnect();
        if (!oled_online) {
            return;
        }
        screen_on = false;
        offset = FRAME_BYTES;
    }

    bool note_changed = (view->mode == MODE_MELODY || view->mode == MODE_SONG) &&
                        view->note_index != drawn_note;
    if (view->mode != drawn_mode ||
        (offset == FRAME_BYTES &&
         (note_changed || !screen_on || now - last_frame >= FRAME_MS))) {
        static const uint8_t window[] = {0x21, 0, WIDTH - 1, 0x22, 0, HEIGHT / 8 - 1};
        render(view);
        drawn_mode = view->mode;
        drawn_note = view->note_index;
        last_frame = now;
        offset = 0U;
        if (!oledWrite(0x00U, window, sizeof(window))) {
            oled_online = false;
        }
        return;
    }

    if (offset < FRAME_BYTES) {
        /* Satu potongan per iterasi agar debounce dan timer nada tetap responsif. */
        if (!oledWrite(0x40U, pixels + offset, CHUNK_BYTES)) {
            oled_online = false;
            return;
        }
        offset += CHUNK_BYTES;
        if (offset == FRAME_BYTES) {
            if (!screen_on) {
                static const uint8_t on = 0xAFU;
                oled_online = oledWrite(0x00U, &on, 1U);
                screen_on = oled_online;
            }
            if (screen_on) {
                ++oled_frame_count;
            }
        }
    }
}
