/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef LOCK_ART_H
#define LOCK_ART_H

#include "thumb.h"
#include <stdint.h>

/* The cover of the song that plays, read from the copy the player already
 * holds in RAM for Now Playing and scaled into the 32 x 32 square. Nothing is
 * loaded from the disk and nothing else is kept.
 *
 * `id` names the song (its iTunes persistent ID). A new ID asks the player at
 * once; asking again for the same ID asks again only when art_retry_ms says
 * one is due, and does nothing once the cover is in. Until then the lock
 * screen draws its music note. UI task, outside the player lock (the player's
 * call takes it). */
void art_update(uint64_t id);

/* While the song's cover isn't in and asks remain: ms until the next one is
 * due (at least 50). 0 when there is nothing to retry. */
uint32_t art_retry_ms(void);

/* The square as a BMap for rv_gfx_bmap, or NULL when there is no cover. */
const void *art_bitmap(void);

/* Forgets the song and its cover (the extension unloads). */
void art_stop(void);

#endif
