/* SPDX-License-Identifier: GPL-3.0-only */

/* The lock screen's layout and drawing, without firmware calls: the
 * background, the clock face, the date, and the song with its progress. */

#include "screen.h"
#include "face.h"
#include "rv_libc.h"
#include "rv_ui.h"
#include "shared.h"
#include "thumb.h"

static void fill(int x, int y, int w, int h, rv_color c)
{
    if (w <= 0 || h <= 0)
        return;
    struct rv_rect r = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
    rv_gfx_fill(&r, c);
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
static const char *fit(uint8_t font, const char *text,
                       int width, char *out, uint32_t capacity)
{
    if (rv_gfx_measure(font, text) <= width)
        return text;
    uint32_t length = rv_copy_utf8(out, capacity - 3, text);
    while (length) {
        do
            length--;
        while (length && (out[length] & 0xc0) == 0x80);
        memcpy(out + length, "\xe2\x80\xa6", 4); /* … */
        if (rv_gfx_measure(font, out) <= width)
            break;
    }
    return out;
}

static void line(int x, int y, int width, uint8_t font,
                 rv_color c, const char *text, int8_t align)
{
    char cut[TEXT_MAX + 4];
    struct rv_rect r = {(int16_t)x, (int16_t)y, (int16_t)width,
                        (int16_t)rv_gfx_line_height(font)};
    rv_gfx_text_in(&r, font, c, fit(font, text, width, cut, sizeof cut), align);
}

static void background(int mode, int width, int height,
                       rv_color base, rv_color accent)
{
    switch (mode) {
    case BACKGROUND_TINT:
        fill(0, 0, width, height, rv_gfx_mix(base, accent, 40));
        break;
    case BACKGROUND_GRADIENT: {
        /* The colour at the top fading into the background by 70 %. */
        int fade = height * 7 / 10;
        for (int y = 0; y < height; y += 3) {
            int w = y >= fade ? 0 : 120 * (fade - y) / fade;
            fill(0, y, width, 3, rv_gfx_mix(base, accent, (uint8_t)w));
        }
        break;
    }
    default:
        fill(0, 0, width, height, base);
        break;
    }
}

static void progress(int y, int width, const struct lock_view *v,
                     const struct face_ink *ink, rv_color track, struct rv_rect *area)
{
    int h = rv_gfx_line_height(RV_FONT_TEXT);
    char elapsed[12], remaining[12];
    uint32_t pos = v->position, len = v->duration;
    if (pos > len)
        pos = len;
    rv_format_duration(elapsed, sizeof elapsed, pos / 1000);
    remaining[0] = '-';
    rv_format_duration(remaining + 1, sizeof remaining - 1, (len - pos) / 1000);
    int side = rv_gfx_measure(RV_FONT_TEXT, "-00:00") + 8;
    line(8, y, side - 4, RV_FONT_TEXT, ink->dim, elapsed, RV_ALIGN_LEFT);
    line(width - side - 4, y, side - 4, RV_FONT_TEXT, ink->dim, remaining,
         RV_ALIGN_RIGHT);
    int left = side + 4, bar = width - 2 * left, bar_y = y + h / 2 - 2;
    fill(left, bar_y, bar, 4, track);
    if (len)
        fill(left, bar_y, (int)((uint64_t)bar * pos / len), 4, ink->ink);
    *area = (struct rv_rect){0, (int16_t)y, (int16_t)width, (int16_t)h};
}

/* The cover square's stand-in: a music note on a soft tile. */
static void placeholder(int x, int y, rv_color tile, rv_color note)
{
    fill(x, y, THUMB_SIZE, THUMB_SIZE, tile);
    fill(x + 9, y + 20, 7, 6, note);  /* head */
    fill(x + 10, y + 19, 5, 8, note);
    fill(x + 15, y + 7, 2, 16, note); /* stem */
    fill(x + 17, y + 7, 5, 2, note);  /* flag */
    fill(x + 19, y + 9, 4, 2, note);
    fill(x + 21, y + 11, 2, 4, note);
}

static int larger(int a, int b)
{
    return a > b ? a : b;
}

void lock_draw(int width, int height, const struct lock_view *v,
               struct lock_areas *out)
{
    rv_color base = rv_gfx_color(RV_COLOR_BACKGROUND);
    struct face_ink ink = {rv_gfx_color(RV_COLOR_TEXT), 0, rv_gfx_color(RV_COLOR_DIM)};
    if (v->background == BACKGROUND_BLACK) {
        base = RV_RGB(0, 0, 0);
        ink.text = RV_RGB(255, 255, 255);
        ink.dim = RV_RGB(150, 150, 150);
    }
    struct hsb custom = {v->hue, v->saturation, v->brightness};
    struct rgb accent = lock_color(v->color, custom, to_rgb(ink.text));
    struct rgb theme;
    if (v->color == COLOR_THEME && lock_theme_accent(&theme))
        accent = theme;
    if (v->background == BACKGROUND_BLACK && color_luma(accent) < 80)
        accent = color_mix(accent, (struct rgb){255, 255, 255}, 96);
    ink.ink = to_color(accent);
    background(v->background, width, height, base, ink.ink);

    int title_h = rv_gfx_line_height(RV_FONT_TITLE), text_h = rv_gfx_line_height(RV_FONT_TEXT);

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
    int face_h = face_height(v->style, &area, &v->now, v->hours24, v->seconds);
    area.y = (int16_t)(top + (room - face_h) / 2);
    area.height = (int16_t)face_h;
    out->clock = area;
    out->progress = (struct rv_rect){0, 0, 0, 0};
    int below = face_draw(v->style, &area, &v->now, v->hours24, v->seconds, &ink);

    if (v->date) {
        char text[48];
        clock_date(&v->now, v->hours24, text, sizeof text);
        line(16, below + 4, width - 32, RV_FONT_TEXT, ink.dim, text,
             RV_ALIGN_CENTER);
    }

    if (song) {
        int y = block_top;
        fill(width / 6, y - 7, width - width / 3, 1, rv_gfx_mix(base, ink.text, 64));
        if (cover) {
            /* The square and the lines beside it, centred as one group. */
            int gap = 8, room_w = width - 32 - THUMB_SIZE - gap;
            int text_w = rv_gfx_measure(RV_FONT_TITLE, v->title);
            if (artist)
                text_w = larger(text_w, rv_gfx_measure(RV_FONT_TEXT, v->artist));
            if (text_w > room_w)
                text_w = room_w;
            int x = (width - THUMB_SIZE - gap - text_w) / 2;
            int square_y = y + (song_h - THUMB_SIZE) / 2;
            if (v->art)
                rv_gfx_bmap(x, square_y, v->art);
            else
                placeholder(x, square_y, rv_gfx_mix(base, ink.text, 36),
                            rv_gfx_mix(base, ink.text, 150));
            int text_x = x + THUMB_SIZE + gap, line_y = y + (song_h - lines_h) / 2;
            line(text_x, line_y, text_w, RV_FONT_TITLE, ink.text, v->title,
                 RV_ALIGN_LEFT);
            if (artist)
                line(text_x, line_y + title_h, text_w, RV_FONT_TEXT, ink.dim, v->artist,
                     RV_ALIGN_LEFT);
            y += song_h;
        } else {
            line(16, y, width - 32, RV_FONT_TITLE, ink.text, v->title,
                 RV_ALIGN_CENTER);
            y += title_h;
            if (artist) {
                line(16, y, width - 32, RV_FONT_TEXT, ink.dim, v->artist,
                     RV_ALIGN_CENTER);
                y += text_h;
            }
        }
        if (bar)
            progress(y + 2, width, v, &ink, rv_gfx_mix(base, ink.text, 48),
                     &out->progress);
    } else if (v->hint) {
        line(16, block_top, width - 32, RV_FONT_TEXT, ink.dim, v->hint,
             RV_ALIGN_CENTER);
    }
}
