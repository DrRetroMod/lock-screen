/* SPDX-License-Identifier: GPL-3.0-only */

/* The lock screen's clock without any firmware calls, so it runs in the host
 * tests: the digits and suffix of the big clock, its layout, the weekday and
 * the date line. */

#include "clock.h"
#include "rv_libc.h"

const uint8_t clock_segments[10] = {
    0x3f, /* 0: all but the middle */
    0x06, /* 1: the right side */
    0x5b, /* 2 */
    0x4f, /* 3 */
    0x66, /* 4 */
    0x6d, /* 5 */
    0x7d, /* 6 */
    0x07, /* 7 */
    0x7f, /* 8 */
    0x6f, /* 9 */
};

static const char *const weekdays[7] = {
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday",
};

static const char *const months[12] = {
    "January", "February", "March",     "April",   "May",      "June",
    "July",    "August",   "September", "October", "November", "December",
};

/* Sakamoto's method. */
int clock_weekday(int year, int month, int day)
{
    static const uint8_t offset[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (month < 1 || month > 12)
        return 0;
    if (month < 3)
        year--;
    return (year + year / 4 - year / 100 + year / 400 + offset[month - 1] + day) % 7;
}

void clock_face(const struct clock_time *time, int hours24, struct clock_face *out)
{
    int hour = time->hour % 24, minute = time->minute % 60;
    out->suffix = 0;
    if (!hours24) {
        out->suffix = hour < 12 ? "AM" : "PM";
        hour %= 12;
        if (hour == 0)
            hour = 12;
    }
    uint8_t *d = out->digits;
    if (hours24 || hour >= 10)
        *d++ = (uint8_t)(hour / 10);
    *d++ = (uint8_t)(hour % 10);
    *d++ = (uint8_t)(minute / 10);
    *d++ = (uint8_t)(minute % 10);
    out->count = (uint8_t)(d - out->digits);
}

uint32_t clock_date(const struct clock_time *time, int hours24, char *out,
                    uint32_t capacity)
{
    if (time->month < 1 || time->month > 12) {
        if (capacity)
            out[0] = 0;
        return 0;
    }
    const char *weekday = weekdays[clock_weekday(time->year, time->month, time->day)];
    const char *month = months[time->month - 1];
    return hours24 ? rv_format(out, capacity, "%s %d %s", weekday, time->day, month)
                   : rv_format(out, capacity, "%s, %s %d", weekday, month, time->day);
}

void clock_metrics(int digit_height, struct clock_metrics *out)
{
    out->digit_height = digit_height;
    out->digit_width = digit_height * 9 / 16;
    out->thickness = digit_height / 9 > 2 ? digit_height / 9 : 2;
    out->gap = out->thickness + 2;
    out->colon_width = out->thickness;
}

int clock_face_width(const struct clock_face *face, const struct clock_metrics *m)
{
    /* Digits with a gap between each, and a colon with a gap either side. */
    return face->count * m->digit_width + (face->count - 1) * m->gap + m->colon_width +
           m->gap;
}

const uint8_t clock_dots[10][7] = {
    {0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e}, /* 0 */
    {0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e}, /* 1 */
    {0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f}, /* 2 */
    {0x1f, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0e}, /* 3 */
    {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02}, /* 4 */
    {0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e}, /* 5 */
    {0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e}, /* 6 */
    {0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, /* 7 */
    {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e}, /* 8 */
    {0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c}, /* 9 */
};

int clock_dots_width(const struct clock_face *face, int pitch)
{
    /* Digits, a gap after each but the last, and the colon with its gap. */
    return (face->count * 5 + (face->count - 1) + 2) * pitch - pitch / 4;
}

const int16_t clock_sine[60] = {
    0, 1713, 3406, 5063, 6664, 8192, 9630, 10963, 12176, 13255,
    14189, 14968, 15582, 16026, 16294, 16384, 16294, 16026, 15582, 14968,
    14189, 13255, 12176, 10963, 9630, 8192, 6664, 5063, 3406, 1713,
    0, -1713, -3406, -5063, -6664, -8192, -9630, -10963, -12176, -13255,
    -14189, -14968, -15582, -16026, -16294, -16384, -16294, -16026, -15582, -14968,
    -14189, -13255, -12176, -10963, -9630, -8192, -6664, -5063, -3406, -1713,
};

/* a * b / 16384, rounded half away from zero. */
static int q14(int a, int b)
{
    int p = a * b;
    return p >= 0 ? (p + 8192) >> 14 : -((-p + 8192) >> 14);
}

void clock_hand(int cx, int cy, int length, int position, int *x, int *y)
{
    position = (position % 60 + 60) % 60;
    *x = cx + q14(length, clock_sine[position]);
    *y = cy - q14(length, clock_sine[(position + 15) % 60]);
}

int clock_hour_position(const struct clock_time *time)
{
    return (time->hour % 12) * 5 + (time->minute % 60) / 12;
}

uint32_t clock_next_wake(int second, int open, int every_second, int song)
{
    if (!open)
        return CLOCK_GUARD_MS;
    if (every_second)
        return 1000;
    uint32_t step = song ? CLOCK_SONG_MS : 60000;
    int s = second < 0 ? 0 : second % 60;
    uint32_t to_minute = (uint32_t)(60 - s) * 1000 + CLOCK_MINUTE_SLACK_MS;
    return to_minute < step ? to_minute : step;
}
