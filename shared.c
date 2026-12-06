/* SPDX-License-Identifier: GPL-3.0-only */

#include "shared.h"
#include "rv_api.h"

const char *const style_labels[STYLE_COUNT] = {"Segment", "Thin", "Dots", "Analog"};

const char *const color_labels[COLOR_COUNT] = {
    "Match Theme", "Neutral", "Blue",   "Red",  "Orange", "Yellow",
    "Green",       "Teal",    "Indigo", "Purple", "Pink", "Custom",
};

const char *const background_labels[BACKGROUND_COUNT] = {"Plain", "Tint", "Gradient",
                                                         "Black"};

/* The Theme Color presets: readable on the light and the dark background. */
static const struct rgb presets[COLOR_COUNT] = {
    [COLOR_BLUE] = {35, 108, 197},   [COLOR_RED] = {204, 36, 48},
    [COLOR_ORANGE] = {212, 96, 16},  [COLOR_YELLOW] = {190, 146, 0},
    [COLOR_GREEN] = {36, 148, 68},   [COLOR_TEAL] = {0, 128, 140},
    [COLOR_INDIGO] = {84, 72, 196},  [COLOR_PURPLE] = {142, 70, 182},
    [COLOR_PINK] = {212, 52, 124},
};

/* RepriseOS's stock roles (RVX API 2.4), which the core keeps while no
 * Appearance theme or accent is set: the highlight and the accent text. Dark
 * Mode on its own keeps the stock accent, so it is no theme here. */
static const rv_color stock_accent[2] = {0xff0084dc, 0xff3185d0};

int lock_theme_accent(struct rgb *accent)
{
    rv_color highlight = rv_gfx_color(RV_COLOR_HIGHLIGHT) | 0xff000000u;
    rv_color text = rv_gfx_color(RV_COLOR_ACCENT_TEXT) | 0xff000000u;
    if (highlight == stock_accent[0] && text == stock_accent[1])
        return 0;
    accent->r = (uint8_t)(text >> 16);
    accent->g = (uint8_t)(text >> 8);
    accent->b = (uint8_t)text;
    return 1;
}

struct rgb lock_color(int choice, struct hsb custom, struct rgb neutral)
{
    if (choice == COLOR_CUSTOM)
        return color_from_hsb(custom);
    if (choice <= COLOR_NEUTRAL || choice >= COLOR_CUSTOM)
        return neutral;
    return presets[choice];
}
