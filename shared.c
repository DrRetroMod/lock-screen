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

/* RepriseOS's stock roles (as Theme Color restores them), light and dark:
 * the highlight, the accent text and the selection bar's end. */
static const rv_color stock_accents[2][3] = {
    {0xff2688db, 0xff1479d5, 0xff2278cc},
    {0xff157fc4, 0xff30abff, 0xff145e90},
};

int lock_theme_accent(const struct rv_gfx *g, struct rgb *accent)
{
    rv_color now[3] = {g->color(RV_COLOR_HIGHLIGHT) | 0xff000000u,
                       g->color(RV_COLOR_ACCENT_TEXT) | 0xff000000u,
                       g->color(RV_COLOR_BAR_END) | 0xff000000u};
    for (int mode = 0; mode < 2; mode++)
        if (now[0] == stock_accents[mode][0] && now[1] == stock_accents[mode][1] &&
            now[2] == stock_accents[mode][2])
            return 0;
    accent->r = (uint8_t)(now[1] >> 16);
    accent->g = (uint8_t)(now[1] >> 8);
    accent->b = (uint8_t)now[1];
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
