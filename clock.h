/* SPDX-License-Identifier: GPL-3.0-only */

#ifndef LOCK_CLOCK_H
#define LOCK_CLOCK_H

#include <stdint.h>

/* Local time as the iPod's clock keeps it; month 1 to 12. */
struct clock_time {
    int year, month, day, hour, minute, second;
};

/* The big clock: `count` digits (3 or 4) with a colon after the first
 * `count - 2`, and "AM", "PM" or NULL after them. */
struct clock_face {
    uint8_t digits[4];
    uint8_t count;
    const char *suffix;
};

/* The seven segments of a digit: bit 0 top, then clockwise (1 top right,
 * 2 bottom right, 3 bottom, 4 bottom left, 5 top left) and 6 the middle. */
extern const uint8_t clock_segments[10];

/* 0 Sunday to 6 Saturday, for a date from 1900 on. */
int clock_weekday(int year, int month, int day);

/* The face for `time`: 12-hour drops a leading zero and adds the suffix
 * (12:05 AM after midnight); 24-hour always shows four digits. */
void clock_face(const struct clock_time *time, int hours24, struct clock_face *out);

/* "Friday, November 27" with a 12-hour clock, "Friday 27 November" with 24;
 * empty for a month out of range. Returns the length written. */
uint32_t clock_date(const struct clock_time *time, int hours24, char *out,
                    uint32_t capacity);

/* The big clock's layout in pixels, from the digit height. */
struct clock_metrics {
    int digit_width, digit_height, thickness, gap, colon_width;
};
void clock_metrics(int digit_height, struct clock_metrics *out);
int clock_face_width(const struct clock_face *face, const struct clock_metrics *m);

/* The Dots style: 5 x 7 dot-matrix digits, a row a byte, bit 4 the left
 * column. */
extern const uint8_t clock_dots[10][7];
/* The width of a Dots face at `pitch` pixels a dot: five columns a digit, a
 * column between digits, and a column of colon with a gap after it; the
 * last dot is a quarter pitch short of its cell. */
int clock_dots_width(const struct clock_face *face, int pitch);

/* The Analog style. sin of i * 6 degrees in Q14, for i 0 to 59. */
extern const int16_t clock_sine[60];
/* The end of a hand `length` pixels from (cx, cy) at `position` sixtieths of
 * a turn clockwise from 12, rounded to the nearest pixel. */
void clock_hand(int cx, int cy, int length, int position, int *x, int *y);
/* The hands' positions in sixtieths: the hour hand moves between the hours. */
int clock_hour_position(const struct clock_time *time);

/* How many ms until the lock screen's timer should wake again, at `second`
 * past the minute. `open`: the screen is up (else the guard only watches to
 * reopen it, every CLOCK_GUARD_MS). `every_second`: seconds are shown. `song`:
 * a song is shown, checked every CLOCK_SONG_MS for changes and progress.
 * Otherwise once a minute. Every wake but the guard's lands on the minute
 * change when that comes sooner, CLOCK_MINUTE_SLACK_MS after it so the clock
 * has rolled over. */
enum {
    CLOCK_GUARD_MS = 10000,
    CLOCK_SONG_MS = 5000,
    CLOCK_MINUTE_SLACK_MS = 50,
};
uint32_t clock_next_wake(int second, int open, int every_second, int song);

#endif
