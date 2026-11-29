/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef LOCK_THUMB_H
#define LOCK_THUMB_H

#include <stdint.h>

/* The cover square beside the song title, in pixels. */
enum { THUMB_SIZE = 32 };

/* Scales an RGB565 picture, `width` x `height` with rows `row_bytes` apart,
 * into a `size` x `size` square at `out`, rows `pitch` pixels apart, each
 * output pixel the average of the source pixels it covers. The source is
 * centre-cropped to a square first. */
void thumb_scale(const uint8_t *pixels, int width, int height, int row_bytes,
                 uint16_t *out, int size, int pitch);

#endif
