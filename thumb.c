/* SPDX-License-Identifier: GPL-3.0-only */

/* The cover square's maths without firmware calls, so the host tests run it:
 * box-scaling the player's cover to the square. */

#include "thumb.h"

static uint16_t read565(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8); /* little-endian, as the iPod stores it */
}

void thumb_scale(const uint8_t *pixels, int width, int height, int row_bytes,
                 uint16_t *out, int size, int pitch)
{
    int side = width < height ? width : height;
    int left = (width - side) / 2, top = (height - side) / 2;
    for (int oy = 0; oy < size; oy++) {
        int y0 = top + oy * side / size, y1 = top + (oy + 1) * side / size;
        if (y1 <= y0)
            y1 = y0 + 1;
        for (int ox = 0; ox < size; ox++) {
            int x0 = left + ox * side / size, x1 = left + (ox + 1) * side / size;
            if (x1 <= x0)
                x1 = x0 + 1;
            uint32_t r = 0, g = 0, b = 0, n = 0;
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++) {
                    uint16_t c = read565(pixels + y * row_bytes + x * 2);
                    r += c >> 11, g += (c >> 5) & 63, b += c & 31, n++;
                }
            out[oy * pitch + ox] =
                (uint16_t)((r + n / 2) / n << 11 | (g + n / 2) / n << 5 | (b + n / 2) / n);
        }
    }
}
