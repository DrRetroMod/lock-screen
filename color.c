/* SPDX-License-Identifier: GPL-3.0-only */

/* Integer HSB: the ARM926 has no FPU, and the editor redraws often. */

#include "color.h"

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* a * b / 255, rounded to nearest, for a and b in 0..255. */
static int scale255(int a, int b)
{
    return (a * b + 127) / 255;
}

struct rgb color_from_hsb(struct hsb hsb)
{
    int h = hsb.hue % 360;
    if (h < 0)
        h += 360;
    int s = clamp(hsb.saturation, 0, 100) * 255 / 100;
    int v = (clamp(hsb.brightness, 0, 100) * 255 + 50) / 100;
    int sector = h / 60;
    int f = ((h - sector * 60) * 255 + 30) / 60; /* position in the sector, 0..255 */
    int p = scale255(v, 255 - s);
    int q = scale255(v, 255 - scale255(s, f));
    int t = scale255(v, 255 - scale255(s, 255 - f));
    switch (sector) {
    case 0:
        return (struct rgb){v, t, p};
    case 1:
        return (struct rgb){q, v, p};
    case 2:
        return (struct rgb){p, v, t};
    case 3:
        return (struct rgb){p, q, v};
    case 4:
        return (struct rgb){t, p, v};
    default:
        return (struct rgb){v, p, q};
    }
}

struct hsb color_to_hsb(struct rgb c)
{
    int r = c.r, g = c.g, b = c.b;
    int max = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int min = r < g ? (r < b ? r : b) : (g < b ? g : b);
    int delta = max - min;
    struct hsb out = {0, 0, (max * 100 + 127) / 255};
    if (!max || !delta)
        return out;
    out.saturation = (delta * 100 + max / 2) / max;
    int h; /* in sixths of a turn times delta, then degrees */
    if (max == r)
        h = 60 * (g - b);
    else if (max == g)
        h = 60 * (b - r) + 120 * delta;
    else
        h = 60 * (r - g) + 240 * delta;
    h = (h + (h >= 0 ? delta / 2 : -delta / 2)) / delta;
    out.hue = (h % 360 + 360) % 360;
    return out;
}

struct rgb color_mix(struct rgb from, struct rgb to, unsigned weight)
{
    int w = weight > 255 ? 255 : (int)weight;
    return (struct rgb){
        (uint8_t)((from.r * (255 - w) + to.r * w + 127) / 255),
        (uint8_t)((from.g * (255 - w) + to.g * w + 127) / 255),
        (uint8_t)((from.b * (255 - w) + to.b * w + 127) / 255),
    };
}

unsigned color_luma(struct rgb c)
{
    return (77u * c.r + 150u * c.g + 29u * c.b + 128) >> 8;
}

int color_equal(struct rgb a, struct rgb b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

enum {
    GREY_CHROMA = 24, /* below this spread between channels a pixel is grey */
    FULL_CHROMA = 96, /* from this spread on a pixel is fully recoloured */
};

struct rgb color_tint(struct rgb stock, struct rgb accent)
{
    static const struct rgb reference = {35, 108, 197}, white = {255, 255, 255},
                            black = {0, 0, 0};
    int high = stock.r > stock.g ? stock.r : stock.g;
    int low = stock.r < stock.g ? stock.r : stock.g;
    high = stock.b > high ? stock.b : high;
    low = stock.b < low ? stock.b : low;
    int chroma = high - low;
    if (chroma < GREY_CHROMA)
        return stock;
    /* As much lighter or darker than the stock blue as the pixel is. */
    int luma = (int)color_luma(stock), base = (int)color_luma(reference);
    struct rgb shade =
        luma >= base
            ? color_mix(accent, white, (unsigned)((luma - base) * 255 / (255 - base)))
            : color_mix(accent, black, (unsigned)((base - luma) * 255 / base));
    /* Faintly tinted pixels, at the edges of the art, move only partly. */
    unsigned weight =
        chroma >= FULL_CHROMA
            ? 255u
            : (unsigned)((chroma - GREY_CHROMA) * 255 / (FULL_CHROMA - GREY_CHROMA));
    return color_mix(stock, shade, weight);
}

void color_hex(struct rgb c, char out[8])
{
    static const char digits[] = "0123456789ABCDEF";
    const uint8_t channels[3] = {c.r, c.g, c.b};
    out[0] = '#';
    for (int i = 0; i < 3; i++) {
        out[1 + 2 * i] = digits[channels[i] >> 4];
        out[2 + 2 * i] = digits[channels[i] & 15];
    }
    out[7] = 0;
}
