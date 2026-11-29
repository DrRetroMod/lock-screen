/* SPDX-License-Identifier: GPL-3.0-only */

/* What the main and editor modules agree on: the setting keys, the choices
 * and the colour each stands for. */

#ifndef LOCK_SHARED_H
#define LOCK_SHARED_H

#include "color.h"

enum {
    KEY_CLOCK = 1,       /* labelled int: 0 12-hour, 1 24-hour */
    KEY_NOW_PLAYING = 2, /* bool */
    KEY_STYLE = 3,       /* choice: an enum lock_style */
    KEY_COLOR = 4,       /* before 0.8: the colour, an enum lock_color minus one;
                            moved to KEY_INK once at load, then left at 0 */
    KEY_HUE = 5,         /* int: degrees, the Custom colour */
    KEY_SATURATION = 6,  /* int: percent */
    KEY_BRIGHTNESS = 7,  /* int: percent */
    KEY_BACKGROUND = 8,  /* choice: an enum lock_background */
    KEY_DATE = 9,        /* bool */
    KEY_SECONDS = 10,    /* bool */
    KEY_PROGRESS = 11,   /* bool: the song's position under it */
    KEY_ARTWORK = 12,    /* bool: the cover beside the title; off by default */
    KEY_ENABLED = 13,    /* bool: Lock Screen on; off unbinds every hook */
    KEY_UNLOCK_LIGHT = 14, /* bool: unlocking an awake iPod lights the screen */
    KEY_STAY = 15,       /* bool: unlocking while playing keeps the lock screen up
                            until the wheel turns */
    KEY_INK = 16,        /* choice: an enum lock_color, the clock's colour */
};

enum lock_style { STYLE_SEGMENT, STYLE_THIN, STYLE_DOTS, STYLE_ANALOG, STYLE_COUNT };

enum lock_color {
    COLOR_THEME,   /* the theme's accent when a theme recolours the iPod (such as
                      Theme Color), otherwise as Neutral; the default */
    COLOR_NEUTRAL, /* the theme's text colour: follows Dark Mode */
    COLOR_BLUE,
    COLOR_RED,
    COLOR_ORANGE,
    COLOR_YELLOW,
    COLOR_GREEN,
    COLOR_TEAL,
    COLOR_INDIGO,
    COLOR_PURPLE,
    COLOR_PINK,
    COLOR_CUSTOM, /* the hue, saturation and brightness settings */
    COLOR_COUNT,
};

enum lock_background {
    BACKGROUND_PLAIN,    /* the theme's background */
    BACKGROUND_TINT,     /* the background tinted toward the colour */
    BACKGROUND_GRADIENT, /* the colour fading down into the background */
    BACKGROUND_BLACK,
    BACKGROUND_COUNT,
};

/* Where Custom starts: a soft teal. */
enum { DEFAULT_HUE = 190, DEFAULT_SATURATION = 70, DEFAULT_BRIGHTNESS = 80 };

extern const char *const style_labels[STYLE_COUNT];
extern const char *const color_labels[COLOR_COUNT];
extern const char *const background_labels[BACKGROUND_COUNT];

/* The colour of a choice; Neutral and anything unknown give `neutral`, and so
 * does Match Theme: the caller substitutes the theme's accent when there is one
 * (lock_theme_accent). */
struct rgb lock_color(int choice, struct hsb custom, struct rgb neutral);

/* Whether the colour roles differ from the stock ones, light or dark: some
 * extension (Theme Color, a full theme) recolours the interface. Then its
 * accent, as text readable on the background, is in *accent. */
struct rv_gfx;
int lock_theme_accent(const struct rv_gfx *g, struct rgb *accent);

#endif
