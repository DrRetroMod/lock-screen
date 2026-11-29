/* SPDX-License-Identifier: GPL-3.0-only */

/* The lock screen's layout and drawing, without firmware calls: the
 * background, the clock face, the date, and the song with its progress. */

#include "screen.h"
#include "face.h"
#include "rv_libc.h"
#include "rv_ui.h"
#include "shared.h"
#include "thumb.h"

static void fill(const struct rv_gfx *g, int x, int y, int w, int h, rv_color c)
{
    if (w <= 0 || h <= 0)
        return;
    struct rv_rect r = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
    g->fill(&r, c);
}

static struct rgb to_rgb(rv_color c)
{
    return (struct rgb){(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c};
}

static rv_color to_color(struct rgb c)
{
    return RV_RGB(c.r, c.g, c.b);
}

enum { TEXT_MAX = 132 };

/* `text` cut with an ellipsis to fit `width` in `font`, into `out`. */
static const char *fit(const struct rv_gfx *g, uint8_t font, const char *text,
                       int width, char *out, uint32_t capacity)
{
    if (g->measure(font, text) <= width)
        return text;
    uint32_t length = rv_copy_utf8(out, capacity - 3, text);
    while (length) {
        do
            length--;
        while (length && (out[length] & 0xc0) == 0x80);
        memcpy(out + length, "\xe2\x80\xa6", 4); /* … */
        if (g->measure(font, out) <= width)
            break;
    }
    return out;
}

static void line(const struct rv_gfx *g, int x, int y, int width, uint8_t font,
                 rv_color c, const char *text, int8_t align)
{
    char cut[TEXT_MAX + 4];
    struct rv_rect r = {(int16_t)x, (int16_t)y, (int16_t)width,
                        (int16_t)g->line_height(font)};
    g->text_in(&r, font, c, fit(g, font, text, width, cut, sizeof cut), align);
}

static void background(const struct rv_gfx *g, int mode, int width, int height,
                       rv_color base, rv_color accent)
{
    switch (mode) {
    case BACKGROUND_TINT:
        fill(g, 0, 0, width, height, g->mix(base, accent, 40));
        break;
    case BACKGROUND_GRADIENT: {
        /* The colour at the top fading into the background by 70 %. */
        int fade = height * 7 / 10;
        for (int y = 0; y < height; y += 3) {
            int w = y >= fade ? 0 : 120 * (fade - y) / fade;
            fill(g, 0, y, width, 3, g->mix(base, accent, (uint8_t)w));
        }
        break;
    }
    default:
        fill(g, 0, 0, width, height, base);
        break;
    }
}

static void progress(const struct rv_gfx *g, int y, int width, const struct lock_view *v,
                     const struct face_ink *ink, rv_color track, struct rv_rect *area)
{
    int h = g->line_height(RV_FONT_TEXT);
    char elapsed[12], remaining[12];
    uint32_t pos = v->position, len = v->duration;
    if (pos > len)
        pos = len;
    rv_format_duration(elapsed, sizeof elapsed, pos / 1000);
    remaining[0] = '-';
    rv_format_duration(remaining + 1, sizeof remaining - 1, (len - pos) / 1000);
    int side = g->measure(RV_FONT_TEXT, "-00:00") + 8;
    line(g, 8, y, side - 4, RV_FONT_TEXT, ink->dim, elapsed, RV_ALIGN_LEFT);
    line(g, width - side - 4, y, side - 4, RV_FONT_TEXT, ink->dim, remaining,
         RV_ALIGN_RIGHT);
    int left = side + 4, bar = width - 2 * left, bar_y = y + h / 2 - 2;
    fill(g, left, bar_y, bar, 4, track);
    if (len)
        fill(g, left, bar_y, (int)((uint64_t)bar * pos / len), 4, ink->ink);
    *area = (struct rv_rect){0, (int16_t)y, (int16_t)width, (int16_t)h};
}

/* The cover square's stand-in: a music note on a soft tile. */
static void placeholder(const struct rv_gfx *g, int x, int y, rv_color tile, rv_color note)
{
    fill(g, x, y, THUMB_SIZE, THUMB_SIZE, tile);
    fill(g, x + 9, y + 20, 7, 6, note);  /* head */
    fill(g, x + 10, y + 19, 5, 8, note);
    fill(g, x + 15, y + 7, 2, 16, note); /* stem */
    fill(g, x + 17, y + 7, 5, 2, note);  /* flag */
    fill(g, x + 19, y + 9, 4, 2, note);
    fill(g, x + 21, y + 11, 2, 4, note);
}

static int larger(int a, int b)
{
    return a > b ? a : b;
}

void lock_draw(const struct rv_gfx *g, int width, int height, const struct lock_view *v,
               struct lock_areas *out)
{
    rv_color base = g->color(RV_COLOR_BACKGROUND);
    struct face_ink ink = {g->color(RV_COLOR_TEXT), 0, g->color(RV_COLOR_DIM)};
    if (v->background == BACKGROUND_BLACK) {
        base = RV_RGB(0, 0, 0);
        ink.text = RV_RGB(255, 255, 255);
        ink.dim = RV_RGB(150, 150, 150);
    }
    struct hsb custom = {v->hue, v->saturation, v->brightness};
    struct rgb accent = lock_color(v->color, custom, to_rgb(ink.text));
    struct rgb theme;
    if (v->color == COLOR_THEME && lock_theme_accent(g, &theme))
        accent = theme;
    if (v->background == BACKGROUND_BLACK && color_luma(accent) < 80)
        accent = color_mix(accent, (struct rgb){255, 255, 255}, 96);
    ink.ink = to_color(accent);
    background(g, v->background, width, height, base, ink.ink);

    int title_h = g->line_height(RV_FONT_TITLE), text_h = g->line_height(RV_FONT_TEXT);

    /* The bottom block: the song (title, artist, progress) or the hint. */
    int bottom = height - 6;
    int song = v->now_playing && v->title && v->title[0];
    int artist = song && v->artist && v->artist[0];
    int bar = song && v->progress && v->duration;
    int cover = song && v->artwork;
    int lines_h = title_h + (artist ? text_h : 0);
    int song_h = cover ? larger(lines_h, THUMB_SIZE) : lines_h;
    int block = song ? song_h + (bar ? text_h + 2 : 0) : text_h;
    int block_top = bottom - block;

    /* The clock and the date, centred in what is left above the song. */
    int top = height / 20;
    int date_h = v->date ? text_h + 4 : 0;
    int room = block_top - 10 - top - date_h;
    int cap = v->style == STYLE_ANALOG ? room : height * 36 / 100;
    struct rv_rect area = {0, (int16_t)top, (int16_t)width,
                           (int16_t)(room < cap ? room : cap)};
    int face_h = face_height(g, v->style, &area, &v->now, v->hours24, v->seconds);
    area.y = (int16_t)(top + (room - face_h) / 2);
    area.height = (int16_t)face_h;
    out->clock = area;
    out->progress = (struct rv_rect){0, 0, 0, 0};
    int below = face_draw(g, v->style, &area, &v->now, v->hours24, v->seconds, &ink);

    if (v->date) {
        char text[48];
        clock_date(&v->now, v->hours24, text, sizeof text);
        line(g, 16, below + 4, width - 32, RV_FONT_TEXT, ink.dim, text,
             RV_ALIGN_CENTER);
    }

    if (song) {
        int y = block_top;
        fill(g, width / 6, y - 7, width - width / 3, 1, g->mix(base, ink.text, 64));
        if (cover) {
            /* The square and the lines beside it, centred as one group. */
            int gap = 8, room_w = width - 32 - THUMB_SIZE - gap;
            int text_w = g->measure(RV_FONT_TITLE, v->title);
            if (artist)
                text_w = larger(text_w, g->measure(RV_FONT_TEXT, v->artist));
            if (text_w > room_w)
                text_w = room_w;
            int x = (width - THUMB_SIZE - gap - text_w) / 2;
            int square_y = y + (song_h - THUMB_SIZE) / 2;
            if (v->art)
                g->bmap(x, square_y, v->art);
            else
                placeholder(g, x, square_y, g->mix(base, ink.text, 36),
                            g->mix(base, ink.text, 150));
            int text_x = x + THUMB_SIZE + gap, line_y = y + (song_h - lines_h) / 2;
            line(g, text_x, line_y, text_w, RV_FONT_TITLE, ink.text, v->title,
                 RV_ALIGN_LEFT);
            if (artist)
                line(g, text_x, line_y + title_h, text_w, RV_FONT_TEXT, ink.dim, v->artist,
                     RV_ALIGN_LEFT);
            y += song_h;
        } else {
            line(g, 16, y, width - 32, RV_FONT_TITLE, ink.text, v->title,
                 RV_ALIGN_CENTER);
            y += title_h;
            if (artist) {
                line(g, 16, y, width - 32, RV_FONT_TEXT, ink.dim, v->artist,
                     RV_ALIGN_CENTER);
                y += text_h;
            }
        }
        if (bar)
            progress(g, y + 2, width, v, &ink, g->mix(base, ink.text, 48),
                     &out->progress);
    } else if (v->hint) {
        line(g, 16, block_top, width - 32, RV_FONT_TEXT, ink.dim, v->hint,
             RV_ALIGN_CENTER);
    }
}
