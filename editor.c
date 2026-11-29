/* SPDX-License-Identifier: GPL-3.0-only */

/* The Custom Color screen, adapted from Theme Color's editor: a preview of the
 * chosen clock style at 10:09 in the colour being mixed, then Hue, Saturation
 * and Brightness, each a field over a gradient track with a knob at its value.
 * The wheel picks a field, Select edits it, the wheel changes it and Select or
 * Menu steps back; holding Select puts the field back to its default. The
 * first change switches Color to Custom. Loaded only while the screen is
 * open. */

#include "face.h"
#include "rv_canvas.h"
#include "rv_libc.h"
#include "rv_ui.h"
#include "shared.h"

static const struct rv_api *api;
static rv_extension_handle self;

enum { DEPTH_FIELD, DEPTH_EDIT, DEPTHS };

enum { FIELD_HUE, FIELD_SATURATION, FIELD_BRIGHTNESS, FIELD_COUNT };

enum {
    PREVIEW_TOP = 6,
    PREVIEW_HEIGHT = 50,
    FIELDS_TOP = PREVIEW_TOP + PREVIEW_HEIGHT + 10,
    FIELD_HEIGHT = 22,
    TRACK_GAP = 5,
    TRACK_HEIGHT = 8,
    FIELD_PITCH = FIELD_HEIGHT + TRACK_GAP + TRACK_HEIGHT + 7,
    TRACK_MARGIN = 14,
    TRACK_STEP = 2,
    KNOB = 3,
};

static const uint16_t keys[FIELD_COUNT] = {KEY_HUE, KEY_SATURATION, KEY_BRIGHTNESS};
static const int16_t maxima[FIELD_COUNT] = {359, 100, 100};
static const int16_t defaults[FIELD_COUNT] = {DEFAULT_HUE, DEFAULT_SATURATION,
                                              DEFAULT_BRIGHTNESS};
static const uint8_t steps[FIELD_COUNT] = {5, 2, 2};
static const char *const titles[FIELD_COUNT] = {"Hue", "Saturation", "Brightness"};

static struct {
    struct rv_editor input;
    int field;
} editor;

static int value(int field)
{
    return rv_clamp(api->setting_get_int(self, keys[field]), 0, maxima[field]);
}

static struct hsb current(void)
{
    return (struct hsb){value(FIELD_HUE), value(FIELD_SATURATION),
                        value(FIELD_BRIGHTNESS)};
}

static rv_color argb(struct rgb c)
{
    return RV_RGB(c.r, c.g, c.b);
}

static struct rgb along(int field, struct hsb hsb, int at)
{
    switch (field) {
    case FIELD_HUE:
        return color_from_hsb((struct hsb){at, 100, 100});
    case FIELD_SATURATION:
        hsb.saturation = at;
        break;
    default:
        hsb.brightness = at;
        break;
    }
    return color_from_hsb(hsb);
}

/* The chosen style at 10:09:30, the classic watch-advert time, in the colour
 * being mixed, with its hex code. */
static void draw_preview(const struct rv_canvas *c, struct rgb color)
{
    const struct rv_gfx *g = c->gfx;
    struct clock_time sample = {2026, 1, 1, 10, 9, 30};
    struct face_ink ink = {c->colors[RV_CANVAS_TEXT], argb(color),
                           c->colors[RV_CANVAS_MUTED]};
    char hex[8];
    color_hex(color, hex);
    int hex_w = g->measure(RV_FONT_TEXT, "#000000") + 12;
    struct rv_rect area = {0, PREVIEW_TOP, (int16_t)(c->width - hex_w),
                           PREVIEW_HEIGHT};
    face_draw(g, api->setting_get_int(self, KEY_STYLE), &area, &sample, 0, 0, &ink);
    struct rv_rect label = {(int16_t)(c->width - hex_w), PREVIEW_TOP,
                            (int16_t)(hex_w - 8), PREVIEW_HEIGHT};
    g->text_in(&label, RV_FONT_TEXT, ink.dim, hex, RV_ALIGN_RIGHT);
}

static void draw_track(const struct rv_canvas *c, int field, struct hsb hsb, int y)
{
    const struct rv_gfx *g = c->gfx;
    int left = TRACK_MARGIN, width = c->width - 2 * TRACK_MARGIN;
    int max = maxima[field];
    for (int x = 0; x < width; x += TRACK_STEP) {
        int columns = width - x < TRACK_STEP ? width - x : TRACK_STEP;
        int at = rv_clamp((x + columns / 2) * max / (width - 1), 0, max);
        g->fill(&(struct rv_rect){(int16_t)(left + x), (int16_t)y, (int16_t)columns,
                                  TRACK_HEIGHT},
                argb(along(field, hsb, at)));
    }
    int now = value(field);
    int knob = left + now * (width - 1) / max;
    rv_canvas_rect(c, knob - KNOB, y - KNOB, 2 * KNOB + 1, TRACK_HEIGHT + 2 * KNOB,
                   RV_CANVAS_TEXT);
    rv_canvas_rect(c, knob - KNOB + 1, y - KNOB + 1, 2 * KNOB - 1,
                   TRACK_HEIGHT + 2 * KNOB - 2, RV_CANVAS_BACKGROUND);
    g->fill(&(struct rv_rect){(int16_t)(knob - KNOB + 2), (int16_t)(y - KNOB + 2),
                              2 * KNOB - 3, TRACK_HEIGHT + 2 * KNOB - 4},
            argb(along(field, hsb, now)));
}

static const char *label(int field, char *out, uint32_t capacity)
{
    rv_format_int(out, capacity, value(field), field == FIELD_HUE ? "\xc2\xb0" : "%");
    return out;
}

static void draw(const struct rv_context *ctx, const struct rv_gfx *g, int width,
                 int height)
{
    struct rv_canvas c;
    struct hsb hsb = current();
    (void)ctx;
    rv_canvas_begin(&c, g, width, height);
    draw_preview(&c, color_from_hsb(hsb));
    for (int field = 0; field < FIELD_COUNT; field++) {
        char text[16];
        const char *values[1] = {label(field, text, sizeof text)};
        uint8_t state = field != editor.field              ? RV_CELL_IDLE
                        : editor.input.depth == DEPTH_EDIT ? RV_CELL_EDITING
                                                           : RV_CELL_SELECTED;
        int y = FIELDS_TOP + field * FIELD_PITCH;
        rv_canvas_fields(&c, y, FIELD_HEIGHT, &titles[field], values, &state, 1);
        draw_track(&c, field, hsb, y + FIELD_HEIGHT + TRACK_GAP);
    }
}

static void set(int field, int next)
{
    if (api->setting_get_int(self, KEY_INK) != COLOR_CUSTOM)
        api->setting_set_int(self, KEY_INK, COLOR_CUSTOM);
    if (next != value(field))
        api->setting_set_int(self, keys[field], next);
}

static void wheel(int delta)
{
    if (editor.input.depth == DEPTH_FIELD) {
        editor.field = rv_clamp(editor.field + delta, 0, FIELD_COUNT - 1);
        return;
    }
    int next = value(editor.field) + delta * steps[editor.field];
    if (editor.field == FIELD_HUE)
        next = (next % 360 + 360) % 360;
    else
        next = rv_clamp(next, 0, maxima[editor.field]);
    set(editor.field, next);
}

static int input(const struct rv_context *ctx, const struct rv_input *input)
{
    (void)ctx;
    switch (rv_editor_input(&editor.input, input)) {
    case RV_EDITOR_IGNORED:
        return 0;
    case RV_EDITOR_CONSUMED:
        return 1;
    case RV_EDITOR_WHEEL:
        wheel(input->delta);
        break;
    case RV_EDITOR_RESET:
        set(editor.field, defaults[editor.field]);
        break;
    default:
        break;
    }
    api->ui_invalidate(self);
    return 1;
}

static void opened(const struct rv_context *ctx)
{
    (void)ctx;
    memset(&editor, 0, sizeof editor);
    editor.input.depths = DEPTHS;
}

static const struct rv_screen screens[] = {
    RV_SCREEN_CANVAS("custom", "Custom Color", draw, input,
                     .transition = RV_TRANSITION_FROM_PANE, .opened = opened),
};

static const struct rv_descriptor module = {
    .size = sizeof module,
    RV_SCREENS(screens),
};

const struct rv_descriptor *rv_module_entry(const struct rv_api *core,
                                            rv_extension_handle handle)
{
    api = core;
    self = handle;
    return &module;
}
