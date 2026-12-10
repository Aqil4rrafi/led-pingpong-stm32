#ifndef OLED_UI_H
#define OLED_UI_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    MODE_NORMAL,
    MODE_ALL_ON,
    MODE_MELODY,
    MODE_SONG
} AppMode;

enum {
    LED_COUNT = 8U,
    ALL_ON_MS = 5000U,
    NOTE_STEP_MS = 500U
};

typedef struct {
    AppMode mode;
    uint32_t elapsed_ms;
    uint32_t duration_ms;
    uint16_t interval_ms;
    uint16_t note_hz;
    uint8_t led_index;
    uint8_t note_index;
    uint8_t note_count;
    uint8_t pitch;
    uint16_t pwm_permille;
    bool upper_octave;
    bool note_raised;
    bool note_sounding;
} OledView;

void oledInit(void);
void oledUpdate(uint32_t now, const OledView *view);

#endif
