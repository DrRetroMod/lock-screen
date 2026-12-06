/* SPDX-License-Identifier: GPL-3.0-only */

/* Host previews of the lock screen: runs screen.c and face.c against a fake
 * set of rv_gfx_ exports that paints into a 320 x 218 buffer (the canvas under the title bar)
 * and writes PPM files. The text is a stand-in 5 x 7 font stretched to about
 * the stock fonts' size, so these show layout and colour, not exact type.
 *
 *   cc -std=c11 -I$SDK -I. tools/preview.c screen.c face.c clock.c color.c \
 *      shared.c thumb.c $SDK/rv_libc.c $SDK/rv_canvas.c -o build/preview && build/preview build/preview
 *
 * The glyphs are RepriseOS's panic-screen font (payload/panic.c, GPL-3.0). */

#include "screen.h"
#include "osos-2.0.5.h"
#include "rv_canvas.h"
#include "rv_ui.h"
#include "thumb.h"
#include "shared.h"
#include <stdio.h>
#include <string.h>

enum { W = 320, H = 218 };

static uint32_t pixels[H][W];
static rv_color roles[RV_COLOR_ROLE_COUNT];

static const char alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-+:";
static const uint8_t glyphs[][7] = {
    {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},
    {14, 17, 1, 2, 4, 8, 31},     {30, 1, 1, 14, 1, 1, 30},
    {2, 6, 10, 18, 31, 2, 2},     {31, 16, 16, 30, 1, 1, 30},
    {14, 16, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8},
    {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14},
    {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30},
    {14, 17, 16, 16, 16, 17, 14}, {30, 17, 17, 17, 17, 17, 30},
    {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
    {14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17},
    {14, 4, 4, 4, 4, 4, 14},      {7, 2, 2, 2, 2, 18, 12},
    {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
    {17, 27, 21, 21, 17, 17, 17}, {17, 25, 21, 19, 17, 17, 17},
    {14, 17, 17, 17, 17, 17, 14}, {30, 17, 17, 30, 16, 16, 16},
    {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
    {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},
    {17, 17, 17, 17, 17, 17, 14}, {17, 17, 17, 17, 17, 10, 4},
    {17, 17, 17, 21, 21, 21, 10}, {17, 17, 10, 4, 10, 17, 17},
    {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},
    {0, 0, 0, 31, 0, 0, 0},       {0, 4, 4, 31, 4, 4, 0},
    {0, 4, 4, 0, 4, 4, 0}};
static const uint8_t comma[7] = {0, 0, 0, 0, 4, 4, 8}, dot[7] = {0, 0, 0, 0, 0, 0, 4},
                     ellipsis[7] = {0, 0, 0, 0, 0, 0, 21};

enum { ADVANCE = 9, GLYPH_W = 8, GLYPH_H = 14 };

static int height_of(uint8_t font)
{
    return font == RV_FONT_TITLE ? 20 : font == RV_FONT_LARGE ? 26 : 18;
}

static rv_color color(uint8_t role)
{
    return roles[role];
}

static uint32_t blend(uint32_t under, rv_color c)
{
    uint32_t a = c >> 24;
    if (a == 0xff)
        return c & 0xffffff;
    uint32_t out = 0;
    for (int s = 0; s < 24; s += 8) {
        uint32_t x = (under >> s) & 0xff, y = (c >> s) & 0xff;
        out |= ((x * (255 - a) + y * a) / 255) << s;
    }
    return out;
}

static void plot(int x, int y, rv_color c)
{
    if (x >= 0 && x < W && y >= 0 && y < H)
        pixels[y][x] = blend(pixels[y][x], c);
}

static void fill(const struct rv_rect *r, rv_color c)
{
    for (int y = r->y; y < r->y + r->height; y++)
        for (int x = r->x; x < r->x + r->width; x++)
            plot(x, y, c);
}

/* One glyph per character: UTF-8 sequences count as one ("…" or "°"). */
static const uint8_t *glyph(const char **s)
{
    unsigned char c = (unsigned char)**s;
    if (c >= 0x80) {
        int ell = (unsigned char)(*s)[0] == 0xe2 && (unsigned char)(*s)[2] == 0xa6;
        (*s)++;
        while (((unsigned char)**s & 0xc0) == 0x80)
            (*s)++;
        return ell ? ellipsis : NULL;
    }
    (*s)++;
    if (c >= 'a' && c <= 'z')
        c = (unsigned char)(c - 32);
    if (c == ',')
        return comma;
    if (c == '.')
        return dot;
    const char *at = strchr(alphabet, c);
    return at && c ? glyphs[at - alphabet] : NULL;
}

static int measure(uint8_t font, const char *s)
{
    (void)font;
    int n = 0;
    while (*s) {
        glyph(&s);
        n++;
    }
    return n * ADVANCE;
}

static void text(int x, int y, uint8_t font, rv_color c, const char *s)
{
    int top = y + (height_of(font) - GLYPH_H) / 2;
    while (*s) {
        const uint8_t *g = glyph(&s);
        for (int oy = 0; g && oy < GLYPH_H; oy++)
            for (int ox = 0; ox < GLYPH_W; ox++)
                if (g[oy * 7 / GLYPH_H] & 16 >> (ox * 5 / GLYPH_W)) {
                    plot(x + ox, top + oy, c);
                    if (font == RV_FONT_TITLE)
                        plot(x + ox + 1, top + oy, c);
                }
        x += ADVANCE;
    }
}

static void text_in(const struct rv_rect *r, uint8_t font, rv_color c, const char *s,
                    int8_t align)
{
    int w = measure(font, s);
    int x = align == RV_ALIGN_LEFT    ? r->x
            : align == RV_ALIGN_RIGHT ? r->x + r->width - w
                                      : r->x + (r->width - w) / 2;
    text(x, r->y + (r->height - height_of(font)) / 2, font, c, s);
}

static rv_color mix(rv_color from, rv_color to, uint8_t weight)
{
    rv_color out = 0xff000000;
    for (int s = 0; s < 24; s += 8) {
        int a = (from >> s) & 0xff, b = (to >> s) & 0xff;
        out |= (rv_color)((a * (255 - weight) + b * weight + 127) / 255) << s;
    }
    return out;
}

/* An RGB565 BMap as rv_canvas_bmap writes it: bounds top, left, bottom,
 * right. */
static void bmap(int x, int y, const void *block)
{
    const uint8_t *b = block;
    const int32_t *bounds = (const int32_t *)(b + BMap_bounds);
    int stride = *(const uint16_t *)(b + BMap_stride);
    const uint8_t *px = b + BMap_payload;
    for (int r = 0; r < bounds[2] - bounds[0]; r++)
        for (int c = 0; c < bounds[3] - bounds[1]; c++) {
            uint16_t v = *(const uint16_t *)(px + r * stride + c * 2);
            uint32_t red = (v >> 11) * 255 / 31, green = ((v >> 5) & 63) * 255 / 63,
                     blue = (v & 31) * 255 / 31;
            plot(x + c, y + r, 0xff000000u | red << 16 | green << 8 | blue);
        }
}

/* A stand-in album cover: a sunset gradient with a sun, 120 x 120, scaled
 * into the square by the real thumb_scale. */
static uint32_t cover_block[RV_CANVAS_BMAP_BYTES(THUMB_SIZE, THUMB_SIZE) / 4];
static void make_cover(void)
{
    enum { C = 120 };
    static uint8_t src[C * C * 2];
    for (int y = 0; y < C; y++)
        for (int x = 0; x < C; x++) {
            int dx = x - 60, dy = y - 70;
            int r = 255, g = 80 + y, b = 140 - y;
            if (dx * dx + dy * dy < 22 * 22)
                r = 255, g = 230, b = 120;
            if (y > 90)
                r = 40, g = 30, b = 80;
            uint16_t v = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
            src[(y * C + x) * 2] = (uint8_t)v, src[(y * C + x) * 2 + 1] = (uint8_t)(v >> 8);
        }
    uint16_t *out = rv_canvas_bmap(cover_block, THUMB_SIZE, THUMB_SIZE);
    thumb_scale(src, C, C, C * 2, out, THUMB_SIZE, RV_CANVAS_BMAP_PITCH(THUMB_SIZE));
}

/* The core's drawing exports, on the host. */
rv_color(rv_gfx_color)(uint8_t role) { return color(role); }
void(rv_gfx_fill)(const struct rv_rect *r, rv_color c) { fill(r, c); }
void(rv_gfx_text)(int x, int y, uint8_t font, rv_color c, const char *s) { text(x, y, font, c, s); }
int(rv_gfx_measure)(uint8_t font, const char *s) { return measure(font, s); }
int(rv_gfx_line_height)(uint8_t font) { return height_of(font); }
void(rv_gfx_text_in)(const struct rv_rect *r, uint8_t font, rv_color c, const char *s,
                     int8_t align)
{
    text_in(r, font, c, s, align);
}
void(rv_gfx_bmap)(int x, int y, const void *block) { bmap(x, y, block); }
/* rv_canvas.c links it; the lock screen never draws a bar. */
void(rv_gfx_bar)(const struct rv_rect *r) { fill(r, color(RV_COLOR_HIGHLIGHT)); }
rv_color(rv_gfx_mix)(rv_color from, rv_color to, uint8_t weight) { return mix(from, to, weight); }


static void write_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        return;
    }
    fprintf(f, "P6 %d %d 255\n", W, H);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t rgb[3] = {(uint8_t)(pixels[y][x] >> 16), (uint8_t)(pixels[y][x] >> 8),
                              (uint8_t)pixels[y][x]};
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

static void theme(int dark)
{
    roles[RV_COLOR_BACKGROUND] = dark ? RV_RGB(24, 24, 24) : RV_RGB(255, 255, 255);
    roles[RV_COLOR_TEXT] = dark ? RV_RGB(232, 232, 232) : RV_RGB(0, 0, 0);
    roles[RV_COLOR_DIM] = dark ? RV_RGB(150, 150, 150) : RV_RGB(110, 110, 110);
}

struct scene {
    const char *name;
    int dark, style, color, background, hours24, seconds, date, song, progress;
    const char *title;
    int artwork; /* 0 off, 1 a cover, 2 the placeholder */
};

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    make_cover();
    static const struct scene scenes[] = {
        {"1-segment-neutral", 0, STYLE_SEGMENT, COLOR_NEUTRAL, BACKGROUND_PLAIN, 0, 0, 1, 1, 1, NULL, 1},
        {"2-thin-teal-gradient", 0, STYLE_THIN, COLOR_TEAL, BACKGROUND_GRADIENT, 0, 0, 1, 1, 1, NULL, 0},
        {"3-dots-orange-black", 0, STYLE_DOTS, COLOR_ORANGE, BACKGROUND_BLACK, 1, 0, 1, 1, 1, NULL, 2},
        {"4-analog-custom-tint", 0, STYLE_ANALOG, COLOR_CUSTOM, BACKGROUND_TINT, 0, 1, 1, 1, 1, NULL, 2},
        {"5-analog-neutral-dark", 1, STYLE_ANALOG, COLOR_NEUTRAL, BACKGROUND_PLAIN, 0, 1, 1, 0, 0, NULL, 0},
        {"6-segment-pink-dark", 1, STYLE_SEGMENT, COLOR_PINK, BACKGROUND_GRADIENT, 1, 1, 1, 1, 1, NULL, 1},
        {"7-dots-neutral-dark-tint", 1, STYLE_DOTS, COLOR_NEUTRAL, BACKGROUND_TINT, 0, 1, 0, 1, 0, NULL, 0},
        {"8-thin-indigo-long-title", 0, STYLE_THIN, COLOR_INDIGO, BACKGROUND_PLAIN, 0, 0, 1, 1, 1,
         "A Very Long Song Title That Will Not Fit On One Line", 1},
    };
    for (size_t i = 0; i < sizeof scenes / sizeof scenes[0]; i++) {
        const struct scene *s = &scenes[i];
        theme(s->dark);
        struct lock_view v = {
            .now = {2026, 11, 27, 21, 41, 7},
            .title = s->song ? (s->title ? s->title : "Teardrop") : "",
            .artist = s->song ? "Massive Attack" : "",
            .position = 83000,
            .duration = 330000,
            .hint = "Switch Hold off to unlock",
            .style = s->style,
            .color = s->color,
            .background = s->background,
            .hours24 = s->hours24,
            .date = s->date,
            .seconds = s->seconds,
            .now_playing = 1,
            .progress = s->progress,
            .artwork = s->artwork != 0,
            .art = s->artwork == 1 ? cover_block : NULL,
            .hue = DEFAULT_HUE,
            .saturation = DEFAULT_SATURATION,
            .brightness = DEFAULT_BRIGHTNESS,
        };
        struct lock_areas areas;
        memset(pixels, 0, sizeof pixels);
        lock_draw(W, H, &v, &areas);
        char path[512];
        snprintf(path, sizeof path, "%s/%s.ppm", dir, s->name);
        write_ppm(path);
        printf("%s clock %d,%d %dx%d progress y %d\n", s->name, areas.clock.x,
               areas.clock.y, areas.clock.width, areas.clock.height, areas.progress.y);
    }
    return 0;
}
