#ifndef SHOT_COMBO_H
#define SHOT_COMBO_H
#include <stdint.h>
/* Defer single-button actions until release; a chord consumes both buttons
 * until both are up.  This also handles staggered press/release orders. */
typedef struct { uint32_t previous; int consumed; } ShotCombo;
static uint32_t shot_combo_update(ShotCombo *s, uint32_t buttons,
                                  uint32_t mask, int *capture)
{
    uint32_t held = buttons & mask;
    uint32_t single = 0;
    *capture = 0;
    if (s->consumed) {
        if (!held) s->consumed = 0;
    } else if (held == mask) {
        s->consumed = 1;
        *capture = 1;
    } else if (!held) {
        single = s->previous;
    }
    s->previous = held;
    return (buttons & ~mask) | single;
}
#endif
