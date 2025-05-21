#include "rpi.h"
#include "neopixel.h"

// same pin & length as above
enum { pix_pin = 21 };
#define NPX 30
#define SPEED_DELAY 20   // lower = faster

// color wheel helper: pos ∈ [0,255]
static void wheel(uint8_t pos, uint8_t *r, uint8_t *g, uint8_t *b) {
    if (pos < 85) {
        *r = 255 - pos * 3;
        *g = pos * 3;
        *b = 0;
    } else if (pos < 170) {
        pos -= 85;
        *r = 0;
        *g = 255 - pos * 3;
        *b = pos * 3;
    } else {
        pos -= 170;
        *r = pos * 3;
        *g = 0;
        *b = 255 - pos * 3;
    }
}

void notmain(void) {
    kmalloc_init(1);
    caches_enable();
    gpio_set_output(pix_pin);

    neo_t h = neopix_init(pix_pin, NPX);
    uint16_t j = 0;
    while (1) {
        for (int i = 0; i < NPX; i++) {
            uint8_t r, g, b;
            // spread the 0–255 wheel across strip
            wheel((uint8_t)((i * 256 / NPX + j) & 0xFF), &r, &g, &b);
            neopix_write(h, i, r, g, b);
        }
        neopix_flush(h);
        delay_ms(SPEED_DELAY);
        j++;  // advance the whole wheel
    }
}

