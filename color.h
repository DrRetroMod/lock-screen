/* SPDX-License-Identifier: GPL-3.0-only */

/* Colour maths, free of the firmware so the host tests can run it. */

#ifndef THEME_COLOR_COLOR_H
#define THEME_COLOR_COLOR_H
#include <stdint.h>

struct rgb {
    uint8_t r, g, b;
};

/* Hue in degrees (any value, wrapped to 0..359), saturation and brightness
 * 0..100. */
struct hsb {
    int hue, saturation, brightness;
};

struct rgb color_from_hsb(struct hsb hsb);
struct hsb color_to_hsb(struct rgb rgb);
/* Each channel moved from `from` toward `to` by weight/255, rounded. */
struct rgb color_mix(struct rgb from, struct rgb to, unsigned weight);
/* Perceived brightness, 0 (black) to 255 (white). */
unsigned color_luma(struct rgb c);
int color_equal(struct rgb a, struct rgb b);
/* "#RRGGBB" and its NUL. */
void color_hex(struct rgb c, char out[8]);
/* A pixel of stock blue artwork moved onto `accent`: the stock accent fill
 * becomes `accent` exactly, lighter and darker blues become lighter and
 * darker shades of it, and greys (letters, gloss, shadows) stay as they are. */
struct rgb color_tint(struct rgb stock, struct rgb accent);

#endif
