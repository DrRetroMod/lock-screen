/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef LOCK_SCREEN_H
#define LOCK_SCREEN_H

#include "clock.h"
#include "rv_api.h"

/* Everything one draw of the lock screen shows, gathered by main.c from the
 * clock, the player and the settings, so the layout runs in host previews. */
struct lock_view {
    struct clock_time now;
    const char *title, *artist; /* "" when nothing plays */
    uint32_t position, duration; /* ms */
    const char *hint;            /* shown when no song is */
    int style, color, background, hours24;
    int date, seconds, now_playing, progress;
    int artwork;     /* show the cover square */
    const void *art; /* the cover as a THUMB_SIZE BMap, NULL for the placeholder */
    int hue, saturation, brightness;
};

/* What the draw used, so a tick can redraw a part only. */
struct lock_areas {
    struct rv_rect clock, progress;
};

void lock_draw(const struct rv_gfx *g, int width, int height, const struct lock_view *v,
               struct lock_areas *out);

#endif
