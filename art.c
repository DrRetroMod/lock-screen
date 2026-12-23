/* SPDX-License-Identifier: GPL-3.0-only */

/* The cover square, from the cover the player already holds in RAM for Now
 * Playing. The lock screen calls the player's own artwork method, as Now
 * Playing does (NowPlayingModel_GetProperty): MediaPlayer_GetCurrentArtwork in
 * the MediaPlayer_current_artwork_method slot, which takes the player mutex,
 * checks the play queue and calls ArtworkSession_GetImage on the player's
 * MediaPlayer_artwork_session with format -1, the session's own
 * (ArtworkFormat_Cover128, 128 x 128 RGB565, as MediaPlayer_RebuildArtwork
 * sets it). The pixels stay the player's; the
 * lock screen box-scales them into its own 32 x 32 square at once and keeps
 * nothing else.
 *
 * Built as ARM (main_ARM_SOURCES, with sibling calls off): an Apple routine
 * that returns with `mov pc, lr` must be called from ARM and not tail-called.
 * It must not call the SDK's short-call (RV_MODULE_CALL) Thumb functions
 * such as rv_canvas_bmap: from ARM the linker reaches them through a stub
 * whose address word has no relocation (0.3.0's OS PANIC). The BMap header is
 * written here instead, and `make` refuses any such stub. */

#include "art.h"
#include "osos-2.0.5.h"
#include "rv_canvas.h"
#include "rv_libc.h"
#include "thumb.h"

/* What the player's call fills: an ArtworkSessionImage, which Now Playing
 * hands to Bitmap_SetFromArtworkSessionImage. */
enum {
    PC_PIXELS = ArtworkSessionImage_pixels / 4,
    PC_WIDTH = ArtworkSessionImage_width / 4,
    PC_HEIGHT = ArtworkSessionImage_height / 4,
    PC_ROW = ArtworkSessionImage_row_bytes / 4,
    PC_FORMAT = ArtworkSessionImage_format / 4,
    PC_WORDS = ArtworkSessionImage_bytes / 4,
    PLAYER_GET_ART_SLOT = MediaPlayer_current_artwork_method / 4,
    PLAYER_FORMAT = -1, /* the session's own, as Now Playing asks */
};

/* Asks while the player has no cover yet (just after a song change): every
 * 0.5 s four times, then every 5 s ten times, then never for that song. */
enum { FAST_ASKS = 4, FAST_MS = 500, ASKS = 14, SLOW_MS = 5000 };

typedef void (*player_get_art_fn)(void *player, uint32_t *out, uint8_t *available,
                                  int format);

static uint64_t current;
static int tried, have, attempts;
static uint32_t next_us;
static uint32_t block[RV_CANVAS_BMAP_BYTES(THUMB_SIZE, THUMB_SIZE) / 4];

/* rv_canvas_bmap's header, written in place: RGB565, rows padded to a word,
 * bounds top, left, bottom, right. Returns the first pixel. */
static uint16_t *bmap_header(void *b_, int width, int height)
{
    uint8_t *b = b_;
    uint32_t stride = 2 * RV_CANVAS_BMAP_PITCH(width);
    int32_t *bounds = (int32_t *)(b + BMap_bounds);
    for (unsigned i = 0; i < BMap_payload; i++)
        b[i] = 0;
    *(uint16_t *)(b + BMap_format) = BMapFormat_RGB565;
    *(uint16_t *)(b + BMap_stride) = (uint16_t)stride;
    *(uint16_t *)(b + BMap_depth) = 16;
    bounds[0] = 0;
    bounds[1] = 0;
    bounds[2] = height;
    bounds[3] = width;
    *(uint32_t *)(b + BMap_payload_bytes) = stride * (uint32_t)height;
    return (uint16_t *)(b + BMap_payload);
}

/* One ask; 1 when the square now holds the song's cover. */
static int ask(void)
{
    void *player = MediaPlayer_GetInstance();
    if (!player) {
        return 0;
    }
    void **vtable = *(void ***)player;
    /* Only the method this was worked out from. */
    if ((uint32_t)vtable[PLAYER_GET_ART_SLOT] != ADDR_MediaPlayer_GetCurrentArtwork) {
        return 0;
    }
    uint32_t d[PC_WORDS];
    uint8_t available = 0;
    memset(d, 0, sizeof d);
    ((player_get_art_fn)vtable[PLAYER_GET_ART_SLOT])(player, d, &available, PLAYER_FORMAT);
    if (!available) {
        return 0;
    }
    int w = (int)d[PC_WIDTH], h = (int)d[PC_HEIGHT], row = (int)d[PC_ROW];
    if (!d[PC_PIXELS] || (d[PC_FORMAT] & 0xdfff) != BMapFormat_RGB565 || w < 1 ||
        h < 1 || w > 1024 || h > 1024 || row < 2 * w || row > 4096) {
        return 0;
    }
    uint16_t *out = bmap_header(block, THUMB_SIZE, THUMB_SIZE);
    thumb_scale((const uint8_t *)d[PC_PIXELS], w, h, row, out, THUMB_SIZE,
                RV_CANVAS_BMAP_PITCH(THUMB_SIZE));
    return 1;
}

static uint32_t retry_ms(void)
{
    return attempts < FAST_ASKS ? FAST_MS : attempts < ASKS ? SLOW_MS : 0;
}

void art_update(uint64_t id)
{
    if (!tried || id != current) {
        current = id;
        tried = 1;
        have = 0;
        attempts = 0;
    } else if (have || !retry_ms() ||
               (int32_t)(next_us - Clock_GetMicroseconds()) > 0) {
        return; /* in, out of asks, or the next ask isn't due yet */
    }
    have = ask();
    attempts++;
    if (!have)
        next_us = Clock_GetMicroseconds() + retry_ms() * 1000u;
}

uint32_t art_retry_ms(void)
{
    if (!tried || have || !retry_ms())
        return 0;
    int32_t left = (int32_t)(next_us - Clock_GetMicroseconds());
    return left <= 50000 ? 50 : (uint32_t)left / 1000u;
}

const void *art_bitmap(void)
{
    return have ? block : NULL;
}

void art_stop(void)
{
    tried = have = attempts = 0;
    current = 0;
}
