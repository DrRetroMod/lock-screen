/* SPDX-License-Identifier: GPL-3.0-only */

/* Host tests of the clock: digits, suffix, weekday, date line, segments and
 * layout. rv_libc.c supplies rv_format:
 *   cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I$SDK \
 *      test.c clock.c $SDK/rv_libc.c -o build/test-lock-screen && build/test-lock-screen */

#include "clock.h"
#include "shared.h"
#include "rv_api.h"
#include "thumb.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, ...)                                                               \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            failures++;                                                                \
            fprintf(stderr, "%s:%d: ", __FILE__, __LINE__);                            \
            fprintf(stderr, __VA_ARGS__);                                              \
            fputc('\n', stderr);                                                       \
        }                                                                              \
    } while (0)

/* The face as text, "12:05 AM", for comparison. */
static void face_text(int hour, int minute, int hours24, char *out)
{
    struct clock_time t = {2026, 11, 27, hour, minute, 0};
    struct clock_face f;
    clock_face(&t, hours24, &f);
    char *p = out;
    for (int i = 0; i < f.count; i++) {
        if (i == f.count - 2)
            *p++ = ':';
        *p++ = (char)('0' + f.digits[i]);
    }
    if (f.suffix)
        p += snprintf(p, 4, " %s", f.suffix);
    *p = 0;
}

static void faces(void)
{
    static const struct {
        int hour, minute, hours24;
        const char *want;
    } cases[] = {
        {0, 0, 0, "12:00 AM"},  {0, 5, 0, "12:05 AM"},  {9, 41, 0, "9:41 AM"},
        {11, 59, 0, "11:59 AM"}, {12, 0, 0, "12:00 PM"}, {13, 7, 0, "1:07 PM"},
        {23, 59, 0, "11:59 PM"}, {0, 0, 1, "00:00"},     {9, 41, 1, "09:41"},
        {12, 30, 1, "12:30"},    {23, 59, 1, "23:59"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char got[16];
        face_text(cases[i].hour, cases[i].minute, cases[i].hours24, got);
        CHECK(strcmp(got, cases[i].want) == 0, "%02d:%02d %s gave %s", cases[i].hour,
              cases[i].minute, cases[i].hours24 ? "24h" : "12h", got);
    }
    /* Every minute of the day yields digits 0-9 and 3 or 4 of them. */
    for (int h24 = 0; h24 < 2; h24++)
        for (int m = 0; m < 24 * 60; m++) {
            struct clock_time t = {2026, 1, 1, m / 60, m % 60, 0};
            struct clock_face f;
            clock_face(&t, h24, &f);
            CHECK(f.count == 3 || f.count == 4, "count %d", f.count);
            CHECK(!h24 || f.count == 4, "24h count %d", f.count);
            for (int i = 0; i < f.count; i++)
                CHECK(f.digits[i] <= 9, "digit %d", f.digits[i]);
        }
}

static void weekdays(void)
{
    static const struct {
        int y, m, d, want;
    } cases[] = {
        {2026, 11, 27, 5}, /* Friday */
        {2000, 1, 1, 6},   /* Saturday */
        {2000, 2, 29, 2},  /* Tuesday, leap day */
        {1900, 3, 1, 4},   /* Thursday, 1900 is not leap */
        {2024, 12, 31, 2}, /* Tuesday */
        {2007, 9, 5, 3},   /* Wednesday: the iPod Classic's announcement */
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int got = clock_weekday(cases[i].y, cases[i].m, cases[i].d);
        CHECK(got == cases[i].want, "%d-%d-%d gave %d", cases[i].y, cases[i].m,
              cases[i].d, got);
    }
}

static void dates(void)
{
    char out[48];
    struct clock_time t = {2026, 11, 27, 10, 0, 0};
    clock_date(&t, 0, out, sizeof out);
    CHECK(strcmp(out, "Friday, November 27") == 0, "12h date %s", out);
    clock_date(&t, 1, out, sizeof out);
    CHECK(strcmp(out, "Friday 27 November") == 0, "24h date %s", out);
    struct clock_time longest = {2027, 9, 29, 0, 0, 0}; /* Wednesday, September */
    uint32_t n = clock_date(&longest, 0, out, sizeof out);
    CHECK(strcmp(out, "Wednesday, September 29") == 0 && n == strlen(out), "%s", out);
    struct clock_time bad = {2026, 13, 1, 0, 0, 0};
    strcpy(out, "x");
    CHECK(clock_date(&bad, 0, out, sizeof out) == 0 && out[0] == 0, "bad month");
    clock_date(&t, 0, out, 8);
    CHECK(strlen(out) == 7, "cut to %zu", strlen(out));
}

static void segments(void)
{
    /* Segment counts of 0-9 on a seven-segment display. */
    static const int lit[10] = {6, 2, 5, 5, 4, 5, 6, 3, 7, 6};
    for (int d = 0; d < 10; d++) {
        int n = __builtin_popcount(clock_segments[d]);
        CHECK(n == lit[d], "%d lights %d", d, n);
        CHECK(clock_segments[d] < 0x80, "%d uses bit 7", d);
    }
    CHECK(clock_segments[8] == 0x7f, "8 is all segments");
    CHECK(!(clock_segments[0] & 0x40), "0 has no middle");
}

static void layout(void)
{
    /* The clock fits a 320-pixel canvas at the height draw uses (3/10 of a
     * canvas of about 218), with room for the widest suffix. */
    struct clock_metrics m;
    clock_metrics(218 * 3 / 10, &m);
    struct clock_time t = {2026, 1, 1, 23, 58, 0};
    struct clock_face f;
    clock_face(&t, 1, &f);
    int w = clock_face_width(&f, &m);
    CHECK(w > 0 && w < 280, "24h width %d", w);
    clock_face(&t, 0, &f);
    CHECK(clock_face_width(&f, &m) + 40 < 320, "12h width %d", clock_face_width(&f, &m));
    CHECK(m.thickness >= 2 && m.digit_height - 3 * m.thickness >= 2, "segments fit");
    struct clock_metrics tiny;
    clock_metrics(9, &tiny);
    CHECK(tiny.thickness == 2, "minimum thickness %d", tiny.thickness);
}

static void dots(void)
{
    /* Every digit has a lit dot and stays in its 5 columns. */
    for (int d = 0; d < 10; d++) {
        int lit = 0;
        for (int r = 0; r < 7; r++) {
            CHECK(clock_dots[d][r] < 0x20, "%d row %d uses column 6", d, r);
            lit |= clock_dots[d][r];
        }
        CHECK(lit, "%d is blank", d);
    }
    CHECK(clock_dots[8][3] == 0x0e && clock_dots[0][3] == 0x15, "8 and 0 differ");
    /* 4 digits at pitch 8: 20 + 3 + 2 columns, the last dot 2 short. */
    struct clock_time t = {2026, 1, 1, 21, 41, 0};
    struct clock_face f;
    clock_face(&t, 1, &f);
    CHECK(clock_dots_width(&f, 8) == 25 * 8 - 2, "dots width %d", clock_dots_width(&f, 8));
    clock_face(&t, 0, &f); /* 9:41: three digits */
    CHECK(clock_dots_width(&f, 8) == 19 * 8 - 2, "3-digit width %d",
          clock_dots_width(&f, 8));
}

static void hands(void)
{
    int x, y;
    clock_hand(100, 100, 50, 0, &x, &y);
    CHECK(x == 100 && y == 50, "12 at %d,%d", x, y);
    clock_hand(100, 100, 50, 15, &x, &y);
    CHECK(x == 150 && y == 100, "3 at %d,%d", x, y);
    clock_hand(100, 100, 50, 30, &x, &y);
    CHECK(x == 100 && y == 150, "6 at %d,%d", x, y);
    clock_hand(100, 100, 50, 45, &x, &y);
    CHECK(x == 50 && y == 100, "9 at %d,%d", x, y);
    clock_hand(100, 100, 50, 60 + 15, &x, &y);
    CHECK(x == 150 && y == 100, "wraps past 60");
    clock_hand(100, 100, 50, -15, &x, &y);
    CHECK(x == 50 && y == 100, "negative wraps");
    /* Every position lies on the circle, within rounding. */
    for (int i = 0; i < 60; i++) {
        clock_hand(0, 0, 100, i, &x, &y);
        int d2 = x * x + y * y;
        CHECK(d2 >= 99 * 99 && d2 <= 101 * 101, "position %d radius^2 %d", i, d2);
    }
    struct clock_time t = {2026, 1, 1, 21, 41, 0};
    CHECK(clock_hour_position(&t) == 9 * 5 + 3, "9:41 hour at %d", clock_hour_position(&t));
    t.hour = 0, t.minute = 0;
    CHECK(clock_hour_position(&t) == 0, "midnight");
    t.hour = 12, t.minute = 59;
    CHECK(clock_hour_position(&t) == 4, "12:59 at %d", clock_hour_position(&t));
}

static rv_color test_roles[RV_COLOR_ROLE_COUNT];
static rv_color test_role(uint8_t role)
{
    return test_roles[role];
}

static void theme(void)
{
    struct rv_gfx g = {.size = sizeof g, .color = test_role};
    struct rgb c;
    test_roles[RV_COLOR_HIGHLIGHT] = 0xff2688db; /* stock light */
    test_roles[RV_COLOR_ACCENT_TEXT] = 0xff1479d5;
    test_roles[RV_COLOR_BAR_END] = 0xff2278cc;
    CHECK(!lock_theme_accent(&g, &c), "stock light is no theme");
    test_roles[RV_COLOR_HIGHLIGHT] = 0xff157fc4; /* stock dark */
    test_roles[RV_COLOR_ACCENT_TEXT] = 0xff30abff;
    test_roles[RV_COLOR_BAR_END] = 0xff145e90;
    CHECK(!lock_theme_accent(&g, &c), "stock dark is no theme");
    test_roles[RV_COLOR_ACCENT_TEXT] = 0xffcc2430; /* a red theme */
    test_roles[RV_COLOR_HIGHLIGHT] = 0xffcc2430;
    CHECK(lock_theme_accent(&g, &c) && c.r == 0xcc && c.g == 0x24 && c.b == 0x30,
          "theme accent");
    CHECK(strcmp(color_labels[COLOR_THEME], "Match Theme") == 0, "theme label");
}

static void colors(void)
{
    struct rgb neutral = {10, 20, 30};
    struct hsb custom = {0, 100, 100};
    struct rgb c = lock_color(COLOR_NEUTRAL, custom, neutral);
    CHECK(color_equal(c, neutral), "neutral");
    c = lock_color(COLOR_CUSTOM, custom, neutral);
    CHECK(c.r == 255 && c.g == 0 && c.b == 0, "custom red %d,%d,%d", c.r, c.g, c.b);
    c = lock_color(COLOR_BLUE, custom, neutral);
    CHECK(c.r == 35 && c.g == 108 && c.b == 197, "blue");
    CHECK(color_equal(lock_color(-1, custom, neutral), neutral), "below range");
    CHECK(color_equal(lock_color(COLOR_COUNT, custom, neutral), neutral), "above range");
    for (int i = COLOR_BLUE; i < COLOR_CUSTOM; i++) {
        c = lock_color(i, custom, neutral);
        CHECK(!color_equal(c, neutral) && (c.r || c.g || c.b), "preset %d unset", i);
    }
    CHECK(strcmp(color_labels[COLOR_NEUTRAL], "Neutral") == 0, "label");
    CHECK(strcmp(style_labels[STYLE_ANALOG], "Analog") == 0, "style label");
    CHECK(strcmp(background_labels[BACKGROUND_BLACK], "Black") == 0, "bg label");
}

static void thumbs(void)
{
    /* A flat colour stays that colour; a 2x downscale averages each 2x2. */
    enum { S = 64 };
    static uint8_t src[S * S * 2 + 16];
    uint16_t out[THUMB_SIZE * THUMB_SIZE];
    for (int i = 0; i < S * S; i++)
        src[2 * i] = 0x34, src[2 * i + 1] = 0x12; /* 0x1234 little-endian */
    thumb_scale(src, S, S, S * 2, out, THUMB_SIZE, THUMB_SIZE);
    int flat = 1;
    for (int i = 0; i < THUMB_SIZE * THUMB_SIZE; i++)
        flat &= out[i] == 0x1234;
    CHECK(flat, "flat colour changed to %04x", out[0]);

    /* Checkerboard of white and black: every 2x2 averages to mid grey. */
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            uint16_t c = (x + y) % 2 ? 0xffff : 0x0000;
            src[(y * S + x) * 2] = (uint8_t)c, src[(y * S + x) * 2 + 1] = (uint8_t)(c >> 8);
        }
    thumb_scale(src, S, S, S * 2, out, THUMB_SIZE, THUMB_SIZE);
    CHECK((out[0] >> 11) == 16 && ((out[0] >> 5) & 63) == 32 && (out[0] & 31) == 16,
          "checker averaged to %04x", out[0]);

    /* A wide picture is centre-cropped: left and right quarters red, the
     * middle half blue; the square shows only blue. */
    enum { WW = 128, WH = 64 };
    static uint8_t wide[WW * WH * 2];
    for (int y = 0; y < WH; y++)
        for (int x = 0; x < WW; x++) {
            uint16_t c = x < 32 || x >= 96 ? 0xf800 : 0x001f;
            wide[(y * WW + x) * 2] = (uint8_t)c, wide[(y * WW + x) * 2 + 1] = (uint8_t)(c >> 8);
        }
    thumb_scale(wide, WW, WH, WW * 2, out, THUMB_SIZE, THUMB_SIZE);
    int blue = 1;
    for (int i = 0; i < THUMB_SIZE * THUMB_SIZE; i++)
        blue &= out[i] == 0x001f;
    CHECK(blue, "crop leaked red: %04x", out[0]);

    /* Upscaling a tiny picture repeats pixels, never reads past it, and keeps
     * a padded output pitch. */
    uint8_t tiny[2 * 2 * 2] = {0x00, 0xf8, 0xe0, 0x07, 0x1f, 0x00, 0xff, 0xff};
    uint16_t big[THUMB_SIZE * (THUMB_SIZE + 2)];
    thumb_scale(tiny, 2, 2, 4, big, THUMB_SIZE, THUMB_SIZE + 2);
    CHECK(big[0] == 0xf800 && big[THUMB_SIZE - 1] == 0x07e0, "top row %04x %04x", big[0],
          big[THUMB_SIZE - 1]);
    CHECK(big[(THUMB_SIZE - 1) * (THUMB_SIZE + 2)] == 0x001f, "bottom left");
}

static void wakes(void)
{
    /* Closed under Hold: the guard's pace. */
    CHECK(clock_next_wake(30, 0, 1, 1) == CLOCK_GUARD_MS, "guard");
    /* Seconds shown: every second. */
    CHECK(clock_next_wake(30, 1, 1, 1) == 1000, "seconds");
    /* A song shown: 5 s, or sooner to land on the minute. */
    CHECK(clock_next_wake(10, 1, 0, 1) == CLOCK_SONG_MS, "song");
    CHECK(clock_next_wake(57, 1, 0, 1) == 3000 + CLOCK_MINUTE_SLACK_MS, "song near minute");
    /* Nothing but the clock: until the minute changes, at most a minute. */
    CHECK(clock_next_wake(0, 1, 0, 0) == 60000, "clock at :00 %lu",
          (unsigned long)clock_next_wake(0, 1, 0, 0));
    CHECK(clock_next_wake(45, 1, 0, 0) == 15000 + CLOCK_MINUTE_SLACK_MS, "clock at :45");
    CHECK(clock_next_wake(59, 1, 0, 0) == 1000 + CLOCK_MINUTE_SLACK_MS, "clock at :59");
    /* Leap second or garbage from the clock still gives a sane wait. */
    CHECK(clock_next_wake(60, 1, 0, 0) >= 1000 && clock_next_wake(60, 1, 0, 0) <= 60000,
          "second 60");
    CHECK(clock_next_wake(-3, 1, 0, 0) <= 60000 + CLOCK_MINUTE_SLACK_MS, "negative");
    /* Over a whole idle hour with no song: about 60 wakes, not 3600. */
    int wakes = 0;
    for (int t = 0; t < 3600 * 1000;) {
        t += (int)clock_next_wake((t / 1000) % 60, 1, 0, 0);
        wakes++;
    }
    CHECK(wakes >= 59 && wakes <= 62, "%d wakes an hour", wakes);
}

int main(void)
{
    wakes();
    thumbs();
    dots();
    hands();
    theme();
    colors();
    faces();
    weekdays();
    dates();
    segments();
    layout();
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    puts("Lock Screen tests passed");
    return 0;
}
