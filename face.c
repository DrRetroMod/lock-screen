/* SPDX-License-Identifier: GPL-3.0-only */

/* The clock faces, drawn with rv_gfx fills only: no bitmaps, so every size and
 * colour is free. Shared by the lock screen and the Custom Color preview. */

#include "face.h"
#include "rv_libc.h"
#include "shared.h"

static int absolute(int v)
{
    return v < 0 ? -v : v;
}

static void fill(const struct rv_gfx *g, int x, int y, int w, int h, rv_color c)
{
    if (w <= 0 || h <= 0)
        return;
    struct rv_rect r = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
    g->fill(&r, c);
}

/* a / b rounded to nearest, for b > 0. */
static int divide(int a, int b)
{
    return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b);
}

/* A line `thickness` wide: a square stamped at every step of the longer axis. */
static void line(const struct rv_gfx *g, int x0, int y0, int x1, int y1, int thickness,
                 rv_color c)
{
    int dx = x1 - x0, dy = y1 - y0;
    int n = absolute(dx) > absolute(dy) ? absolute(dx) : absolute(dy);
    if (n == 0)
        n = 1;
    int half = thickness / 2;
    for (int i = 0; i <= n; i++)
        fill(g, x0 + divide(dx * i, n) - half, y0 + divide(dy * i, n) - half,
             thickness, thickness, c);
}

/* ---- Segment and Thin ------------------------------------------------- */

static void segment_digit(const struct rv_gfx *g, int x, int y,
                          const struct clock_metrics *m, unsigned int value, rv_color c)
{
    int w = m->digit_width, t = m->thickness;
    int half = (m->digit_height - 3 * t) / 2;
    /* top, top right, bottom right, bottom, bottom left, top left, middle */
    const int box[7][4] = {
        {x + t, y, w - 2 * t, t},
        {x + w - t, y + t, t, half},
        {x + w - t, y + 2 * t + half, t, half},
        {x + t, y + 2 * t + 2 * half, w - 2 * t, t},
        {x, y + 2 * t + half, t, half},
        {x, y + t, t, half},
        {x + t, y + t + half, w - 2 * t, t},
    };
    uint8_t mask = clock_segments[value % 10];
    for (int s = 0; s < 7; s++)
        if (mask & 1u << s)
            fill(g, box[s][0], box[s][1], box[s][2], box[s][3], c);
}

static void metrics(int style, int height, struct clock_metrics *m)
{
    clock_metrics(height, m);
    if (style == STYLE_THIN) {
        m->thickness = height / 16 > 2 ? height / 16 : 2;
        m->colon_width = m->thickness;
        m->gap = m->thickness + 3;
    }
}

/* ---- Dots ------------------------------------------------------------- */

static void dots_digit(const struct rv_gfx *g, int x, int y, int pitch,
                       unsigned int value, rv_color c)
{
    int dot = pitch - pitch / 4;
    for (int row = 0; row < 7; row++)
        for (int col = 0; col < 5; col++)
            if (clock_dots[value % 10][row] & 0x10 >> col)
                fill(g, x + col * pitch, y + row * pitch, dot, dot, c);
}

/* ---- Digits: Segment, Thin and Dots ----------------------------------- */

static int digits_width(int style, const struct clock_face *face, int height)
{
    if (style == STYLE_DOTS)
        return clock_dots_width(face, height / 7);
    struct clock_metrics m;
    metrics(style, height, &m);
    return clock_face_width(face, &m);
}

/* A column beside the digits for the suffix (bottom) and seconds (top). */
static int side_width(const struct rv_gfx *g, const struct clock_face *face, int seconds)
{
    if (!face->suffix && !seconds)
        return 0;
    int a = face->suffix ? g->measure(RV_FONT_TEXT, face->suffix) : 0;
    int b = seconds ? g->measure(RV_FONT_TEXT, "00") : 0;
    return (a > b ? a : b) + 6;
}

/* As tall as the area allows, then smaller until the face fits across. */
static int digits_height(int style, const struct clock_face *face, int side,
                         const struct rv_rect *area)
{
    int height = area->height;
    if (style == STYLE_DOTS)
        height -= height % 7;
    while (height > 14 && digits_width(style, face, height) + side > area->width - 16)
        height -= style == STYLE_DOTS ? 7 : 2;
    return height;
}

static int draw_digits(const struct rv_gfx *g, int style, const struct rv_rect *area,
                       const struct clock_time *time, int hours24, int seconds,
                       const struct face_ink *ink)
{
    struct clock_face face;
    clock_face(time, hours24, &face);
    char second_text[4] = "";
    if (seconds)
        rv_format(second_text, sizeof second_text, "%02d", time->second % 60);
    int side = side_width(g, &face, seconds);
    int height = digits_height(style, &face, side, area);

    int total = digits_width(style, &face, height) + side;
    int x = area->x + (area->width - total) / 2, y = area->y;
    if (style == STYLE_DOTS) {
        int pitch = height / 7, dot = pitch - pitch / 4;
        for (int i = 0; i < face.count; i++) {
            if (i == face.count - 2) {
                fill(g, x, y + 2 * pitch, dot, dot, ink->ink);
                fill(g, x, y + 4 * pitch, dot, dot, ink->ink);
                x += 2 * pitch;
            }
            dots_digit(g, x, y, pitch, face.digits[i], ink->ink);
            x += 6 * pitch;
        }
        x -= pitch;
    } else {
        struct clock_metrics m;
        metrics(style, height, &m);
        for (int i = 0; i < face.count; i++) {
            if (i == face.count - 2) {
                int t = m.thickness;
                fill(g, x, y + height / 3 - t / 2, t, t, ink->ink);
                fill(g, x, y + height * 2 / 3 - t / 2, t, t, ink->ink);
                x += m.colon_width + m.gap;
            }
            segment_digit(g, x, y, &m, face.digits[i], ink->ink);
            x += m.digit_width + m.gap;
        }
        x -= m.gap;
    }

    int line_h = g->line_height(RV_FONT_TEXT);
    if (seconds) {
        struct rv_rect r = {(int16_t)(x + 6), (int16_t)y, (int16_t)side,
                            (int16_t)line_h};
        g->text_in(&r, RV_FONT_TEXT, ink->dim, second_text, RV_ALIGN_LEFT);
    }
    if (face.suffix) {
        struct rv_rect r = {(int16_t)(x + 6), (int16_t)(y + height - line_h),
                            (int16_t)side, (int16_t)line_h};
        g->text_in(&r, RV_FONT_TEXT, ink->dim, face.suffix, RV_ALIGN_LEFT);
    }
    return y + height;
}

/* ---- Analog ----------------------------------------------------------- */

static int draw_analog(const struct rv_gfx *g, const struct rv_rect *area,
                       const struct clock_time *time, int seconds,
                       const struct face_ink *ink)
{
    int size = area->height < area->width ? area->height : area->width;
    int r = size / 2 - 1;
    int cx = area->x + area->width / 2, cy = area->y + r + 1;
    int x0, y0, x1, y1;

    for (int i = 0; i < 60; i++) {
        if (i % 5) {
            clock_hand(cx, cy, r - 2, i, &x0, &y0);
            fill(g, x0 - 1, y0 - 1, 2, 2, ink->dim);
        } else {
            int quarter = i % 15 == 0;
            clock_hand(cx, cy, r - (quarter ? r / 5 : r / 7), i, &x0, &y0);
            clock_hand(cx, cy, r - 1, i, &x1, &y1);
            line(g, x0, y0, x1, y1, quarter ? 4 : 3, ink->ink);
        }
    }

    clock_hand(cx, cy, r * 52 / 100, clock_hour_position(time), &x1, &y1);
    line(g, cx, cy, x1, y1, r / 14 > 3 ? r / 14 : 3, ink->text);
    clock_hand(cx, cy, r * 78 / 100, time->minute % 60, &x1, &y1);
    line(g, cx, cy, x1, y1, r / 20 > 2 ? r / 20 : 2, ink->text);
    if (seconds) {
        clock_hand(cx, cy, r * 86 / 100, time->second % 60, &x1, &y1);
        clock_hand(cx, cy, r / 6, time->second % 60 + 30, &x0, &y0);
        line(g, x0, y0, x1, y1, 1, ink->ink);
    }
    fill(g, cx - 3, cy - 3, 7, 7, ink->ink);
    return cy + r + 1;
}

int face_height(const struct rv_gfx *g, int style, const struct rv_rect *area,
                const struct clock_time *time, int hours24, int seconds)
{
    if (style == STYLE_ANALOG) {
        int size = area->height < area->width ? area->height : area->width;
        return (size / 2 - 1) * 2 + 2;
    }
    if (style < 0 || style >= STYLE_COUNT)
        style = STYLE_SEGMENT;
    struct clock_face face;
    clock_face(time, hours24, &face);
    return digits_height(style, &face, side_width(g, &face, seconds), area);
}

int face_draw(const struct rv_gfx *g, int style, const struct rv_rect *area,
              const struct clock_time *time, int hours24, int seconds,
              const struct face_ink *ink)
{
    if (style == STYLE_ANALOG)
        return draw_analog(g, area, time, seconds, ink);
    if (style < 0 || style >= STYLE_COUNT)
        style = STYLE_SEGMENT;
    return draw_digits(g, style, area, time, hours24, seconds, ink);
}
