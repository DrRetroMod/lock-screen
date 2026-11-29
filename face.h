/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef LOCK_FACE_H
#define LOCK_FACE_H

#include "clock.h"
#include "rv_api.h"

/* The colours a face draws with: `ink` the chosen colour (digits, ticks, the
 * second hand), `text` the hour and minute hands, `dim` minute marks, the
 * suffix and the seconds. */
struct face_ink {
    rv_color text, ink, dim;
};

/* How tall face_draw would draw in `area`, without drawing. */
int face_height(const struct rv_gfx *g, int style, const struct rv_rect *area,
                const struct clock_time *time, int hours24, int seconds);

/* Draws the clock in `style` as large as fits `area`, centred across it and
 * from its top. `seconds` adds the seconds: small beside the digits, or a
 * second hand. Returns the bottom row the face used. */
int face_draw(const struct rv_gfx *g, int style, const struct rv_rect *area,
              const struct clock_time *time, int hours24, int seconds,
              const struct face_ink *ink);

#endif
