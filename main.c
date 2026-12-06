/* SPDX-License-Identifier: GPL-3.0-only */

/* Lock Screen: switching Hold on opens a full-screen canvas with a large
 * clock, the date and the song that plays; switching it off closes it.
 * Settings > Appearance > Lock Screen chooses the clock style, its colour (Neutral follows
 * the theme, or a preset, or a Custom colour mixed in the editor module), the
 * background and what else shows, and opens a preview.
 *
 * SystemUI_HandleHoldChange runs on the UI task (see the tracked Ghidra
 * analysis) when the logical Hold state changes. The filter lets Apple finish
 * first, then defers the push or pop to a one-shot timer, so the screen stack
 * changes outside Apple's event dispatch.
 *
 * Battery and sleep: the iPod sleeps exactly as stock. One one-shot timer
 * runs only while the screen is open and awake, sleeping as long as it can
 * (clock_next_wake): a second only when Seconds is on, 5 seconds while a
 * song plays, otherwise (paused, stopped or no song) until the minute
 * changes. Filters on the iPod's two sleep calls stop it before the iPod
 * sleeps and restart it after. When the iPod brings its own screen forward
 * (Now Playing's idle clock, or the stack rebuilt after sleep), the lock
 * screen yields: no reopening, no drawing, no timer, and it never touches
 * the backlight. A wake
 * reads the clock and checks which song plays without copying its text,
 * and redraws only when something shown changed. Everything else is drawn on the
 * extension's own canvas: no drawing hooks. */

#include "clock.h"
#include "art.h"
#include "screen.h"
#include "osos-2.0.5.h"
#include "rv_api.h"
#include "rv_libc.h"
#include "rv_media.h"
#include "rv_menus.h"
#include "rv_sites.h"
#include "rv_ui.h"
#include "shared.h"

static rv_extension_handle self;

/* Song record field: iTunes persistent ID (64-bit), from Playback Log. */
enum { RECORD_PERSISTENT_ID = 0x110 };

/* iTunesDB media kinds that are video: video, music video, TV show. */
enum { VIDEO_KINDS = 0x02 | 0x20 | 0x40 };

static const char *const clock_labels[] = {"12-Hour", "24-Hour"};

/* One line per value, shown in the pane beside the row and on its choice
 * screen. Clock Color's Match Theme says what the theme check found. */
static const char *const clock_captions[] = {"9:41 PM", "21:41"};
static const char *const style_captions[] = {"Bold Digits", "Light Digits", "Dot Matrix",
                                             "Hands and Ticks"};
static const char *const background_captions[] = {"Your Theme's Background",
                                                  "Washed With the Clock Color",
                                                  "Clock Color Fading Down", "Always Black"};
static const char *ink_caption(const struct rv_context *ctx, uint32_t value);

static const struct rv_setting settings[] = {
    RV_SETTING_CHOICE(KEY_CLOCK, "Time Format", 0, clock_labels, .captions = clock_captions),
    RV_SETTING_BOOL(KEY_NOW_PLAYING, "Show Song", 1),
    RV_SETTING_CHOICE(KEY_STYLE, "Style", STYLE_SEGMENT, style_labels, .captions = style_captions),
    RV_SETTING_INT(KEY_COLOR, "Old Color", 0, 0, COLOR_COUNT - 2), /* moved to KEY_INK */
    RV_SETTING_CHOICE(KEY_INK, "Clock Color", COLOR_THEME, color_labels,
                      .caption_text = ink_caption),
    RV_SETTING_INT(KEY_HUE, "Hue", DEFAULT_HUE, 0, 359),
    RV_SETTING_INT(KEY_SATURATION, "Saturation", DEFAULT_SATURATION, 0, 100),
    RV_SETTING_INT(KEY_BRIGHTNESS, "Brightness", DEFAULT_BRIGHTNESS, 0, 100),
    RV_SETTING_CHOICE(KEY_BACKGROUND, "Background", BACKGROUND_PLAIN, background_labels,
                      .captions = background_captions),
    RV_SETTING_BOOL(KEY_DATE, "Date", 1),
    RV_SETTING_BOOL(KEY_SECONDS, "Seconds", 0),
    RV_SETTING_BOOL(KEY_PROGRESS, "Progress Bar", 1),
    RV_SETTING_BOOL(KEY_ARTWORK, "Artwork", 0),
    RV_SETTING_BOOL(KEY_ENABLED, "Lock Screen", 1),
    RV_SETTING_BOOL(KEY_UNLOCK_LIGHT, "Light on Unlock", 1),
    RV_SETTING_BOOL(KEY_STAY, "Stay While Playing", 1),
};

/* UI task only. */
static struct {
    int theme_seen; /* 0 not drawn yet, 1 stock colours, 2 a theme recolours */
    int shown; /* the lock screen is open */
    int want;  /* Hold is on, as the last change said */
    /* `pending` defers a Hold change; `wake` is the one timer that runs while
     * Hold is on or the screen is open, re-armed after every wake at the
     * interval clock_next_wake chooses. */
    struct rv_timer *pending, *wake, *unlock;
    /* Sleep bookkeeping, so a Hold change around sleep leaves the screen
     * alone: sleep calls so far, when the last one returned (µs), and what
     * they were when Hold last changed. */
    uint32_t sleeps, woke_us, hold_sleeps;
    int hold_near_wake;
    void *controller; /* the open lock screen's Apple controller */
    int asleep;       /* inside the iPod's own sleep call: do nothing */
    int covered;      /* the iPod put its own screen over the lock screen */
    int popping;      /* this extension is closing the lock screen */
    int stay;         /* unlocked while playing: up until the wheel turns */
    struct rv_timer *leave; /* closes it after that first turn */
    void *stale;      /* a lock screen left under Now Playing after a reopen */
    struct rv_timer *watch; /* the short check after locking */
    struct rv_timer *drop;  /* closes the stale screen once it is on top */
    int np_seen;            /* the last check found Now Playing on top */
    int watch_left;         /* checks left in it */
    int reopens;      /* reopens over Now Playing since Hold went on */
    char title[128], artist[128];
    uint32_t position, duration; /* ms */
    uint64_t id;                 /* iTunes persistent ID, for the cover */
    int locked_screen;           /* the open screen was opened by Hold, not Preview */
    void *record;                /* the song the text belongs to */
    uint32_t generation;
    int video;
    /* Whether the position moved since the last wake: paused or stopped
     * music changes nothing, so the timer then sleeps until the minute. */
    uint32_t last_position;
    int moving;
    /* What the last draw showed, to redraw only what changed. */
    int minute, second, elapsed;
} lock = {.minute = -1};

static int setting(uint16_t key)
{
    return rv_setting_get_int(self, key);
}

/* ---- Lock Events ------------------------------------------------------ */

/* The last LOG_SIZE lock-related events, written where they happen (no
 * polling, no redraws), shown in Lock Screen > Diagnostics > Lock Events, to
 * find why Now Playing sometimes shows after locking. */
enum log_kind {
    EV_HOLD,      /* a: locked */
    EV_PUSH,      /* a: rv result */
    EV_POP,       /* a: 1 late unlock */
    EV_SKIP,      /* a: reason, see skip_names */
    EV_OPENED,    /* a: opened by Hold */
    EV_CLOSED,    /* a: closed by this extension */
    EV_COVERED,
    EV_UNCOVERED,
    EV_SLEEP,     /* a: mode */
    EV_WOKE,      /* a: wake flags */
    EV_ART,       /* a: ms the cover attempt took, b: 1 loaded */
    EV_LIGHT,     /* Light on Unlock posted the input event */
    EV_STAY,      /* unlocked while playing: the lock screen stays */
};
enum skip_reason { SKIP_ASLEEP, SKIP_SLEPT, SKIP_NEAR_WAKE, SKIP_VIDEO, SKIP_SHOWN };
static const char *const skip_names[] = {
    "asleep", "iPod slept within 0.5 s", "just woke (1.5 s)", "video playing",
    "already open",
};
enum { LOG_SIZE = 24 };
static struct {
    uint32_t ms;
    uint8_t kind;
    uint32_t a, b; /* b: the screen on top, for Hold and Covered */
} events[LOG_SIZE];
static uint32_t event_count;
static uint32_t lock_screen_id; /* our controller's screen ID, once seen */

static void log_event2(enum log_kind kind, uint32_t a, uint32_t b)
{
    unsigned i = event_count++ % LOG_SIZE;
    events[i].ms = Clock_GetMicroseconds() / 1000u;
    events[i].kind = (uint8_t)kind;
    events[i].a = a;
    events[i].b = b;
}

static void log_event(enum log_kind kind, uint32_t a)
{
    log_event2(kind, a, 0);
}

/* The screen on top of the iPod's Navigator (Navigator_Get, its method at
 * 0x14), and a controller's screen resource ID (method 0x68), read the way
 * the core's Up Next does. RepriseOS gives extension screens a private copy
 * of the controller vtable, so a vtable hook can't tell when the lock screen
 * is covered; asking the Navigator can. */
static void *navigator_top(void)
{
    typedef void *(*top_fn)(void *);
    void *navigator = Navigator_Get();
    return navigator ? RV_METHOD(navigator, 0x14, top_fn)(navigator) : NULL;
}

static uint32_t screen_id(void *controller)
{
    typedef uint32_t (*id_fn)(void *);
    return controller ? RV_METHOD(controller, 0x68, id_fn)(controller) : 0;
}

static void read_time(struct clock_time *out)
{
    uint8_t now[DateTime_bytes] __attribute__((aligned(4)));
    RTC_ReadDateTime((struct DateTime *)now);
    out->year = now[DateTime_year] | now[DateTime_year + 1] << 8;
    out->month = now[DateTime_month];
    out->day = now[DateTime_day];
    out->hour = now[DateTime_hour];
    out->minute = now[DateTime_minute];
    out->second = now[DateTime_second];
}

/* The playing song into `lock`. The position is read every time; the title,
 * artist, length, ID and video flag only when the song differs from the last
 * read (or `force`), since copying the text allocates. Returns 1 when the
 * song changed. */
static int read_track(int force)
{
    uint32_t item[MediaItem_bytes / 4];
    uint32_t text[NativeString_bytes / 4];
    struct NativeString *string = (struct NativeString *)text;
    int changed = 0;

    void *player = rv_player_lock();
    rv_player_current(player, (struct MediaItem *)item);
    int valid = rv_item_valid(item);
    void *record = valid ? RV_FIELD(item, MediaItem_record, void *) : NULL;
    uint32_t generation = valid ? RV_FIELD(item, MediaItem_generation, uint32_t) : 0;
    if (force || record != lock.record || generation != lock.generation) {
        changed = 1;
        lock.record = record;
        lock.generation = generation;
        lock.title[0] = lock.artist[0] = 0;
        lock.duration = 0;
        lock.id = 0;
        lock.video = 0;
        if (valid) {
            const char *t = rv_item_text(item, MediaItem_title_method, string);
            if (t)
                rv_copy_utf8(lock.title, sizeof lock.title, t);
            NativeString_Destroy(string);
            t = rv_item_text(item, MediaItem_artist_method, string);
            if (t)
                rv_copy_utf8(lock.artist, sizeof lock.artist, t);
            NativeString_Destroy(string);
            lock.duration = rv_item_value(item, MediaItem_duration_method);
            uint8_t *r = record;
            /* The song record's persistent ID, as Playback Log reads it. */
            for (int i = 7; i >= 0; i--)
                lock.id = lock.id << 8 | r[RECORD_PERSISTENT_ID + i];
            lock.video = (RV_FIELD(r, MediaRecord_media_kind, uint32_t) & VIDEO_KINDS) != 0;
        }
    }
    lock.position = valid ? MediaPlayer_GetPosition(player) : 0;
    int video = lock.video && !MediaPlayer_IsStopped(player);
    MediaItem_Destroy((struct MediaItem *)item);
    rv_player_unlock(player);
    return changed | (video << 1);
}

/* A video playing now: the lock screen never covers it. */
static int video_playing(void)
{
    return (read_track(0) >> 1) & 1;
}

/* The cover for the song that plays, when Artwork is on: the player's own
 * copy, a lookup in RAM. Outside the player lock: the player's call takes it. */
static void update_art(void)
{
    if (!setting(KEY_ARTWORK) || !setting(KEY_NOW_PLAYING) || !lock.title[0])
        return;
    uint32_t start = Clock_GetMicroseconds();
    const struct art_diag *d = art_diagnostics();
    int before = d->attempts;
    uint64_t id = d->id;
    art_update(lock.id);
    /* Log real attempts only (art_update does nothing when not due). */
    if (d->attempts != before || d->id != id)
        log_event2(EV_ART, (Clock_GetMicroseconds() - start) / 1000u, art_bitmap() != NULL);
}

static int song_shown(void)
{
    return setting(KEY_NOW_PLAYING) && lock.title[0];
}

/* ---- The one timer ---------------------------------------------------- */

/* Hold handling around sleep: see apply(). */
/* HOLD_SETTLE_MS also lets the iPod finish waking the screen and its light
 * before the lock screen closes on unlock: closing a screen while the iPod
 * fades the light in left the light off, some of the time. */
enum { HOLD_SETTLE_MS = 600, WAKE_QUIET_US = 1500000 };
static int near_wake(void);
static void unlock_screen(int late);

static void wake(void *arg);

static void arm(uint32_t ms)
{
    rv_timer_cancel(self, &lock.wake);
    lock.wake = rv_timer_start(self, ms, 0, wake, NULL);
}

/* After every wake, and when the screen opens: how long to sleep. Nothing
 * runs while the screen is closed or the iPod is in its own sleep. */
static void rearm(void)
{
    if (!lock.shown || lock.asleep || lock.covered) {
        rv_timer_cancel(self, &lock.wake);
        return;
    }
    struct clock_time now;
    read_time(&now);
    uint32_t ms = clock_next_wake(now.second, 1, setting(KEY_SECONDS),
                                  song_shown() && lock.moving);
    /* A cover still loading: wake when its next try is due. */
    if (setting(KEY_ARTWORK) && song_shown()) {
        uint32_t retry = art_retry_ms();
        if (retry && retry < ms)
            ms = retry;
    }
    /* Just back from a sleep call: the iPod may only have woken to note
     * something and sleep again. Do nothing until that moment has passed. */
    if (near_wake() && ms < WAKE_QUIET_US / 1000)
        ms = WAKE_QUIET_US / 1000;
    arm(ms);
}

/* While the screen is open: redraw when anything shown changed, always the
 * whole canvas (on RepriseOS ui_invalidate_rect repaints the whole screen but
 * clips the canvas, which lost everything outside the area). */
static int yield_if_covered(void);

static void refresh(void)
{
    if (yield_if_covered())
        return;
    struct clock_time now;
    read_time(&now);
    int changed = now.minute != lock.minute;
    if (read_track(0) & 1) {
        changed = 1;
        update_art();
        lock.moving = 1; /* a new song: look again soon */
    } else {
        lock.moving = lock.position != lock.last_position;
        /* The player had no cover yet (just after a song change):
         * art_update asks again when one is due. */
        if (!art_bitmap() && setting(KEY_ARTWORK)) {
            update_art();
            if (art_bitmap())
                changed = 1;
        }
    }
    lock.last_position = lock.position;
    if (setting(KEY_SECONDS) && now.second != lock.second)
        changed = 1;
    if (setting(KEY_PROGRESS) && song_shown() && (int)(lock.position / 1000) != lock.elapsed)
        changed = 1;
    if (changed)
        rv_ui_invalidate(self, NULL);
}

static void wake(void *arg)
{
    (void)arg;
    lock.wake = NULL; /* a one-shot timer ends by itself */
    if (lock.want && !HoldSwitch_GetLogicalState()) {
        lock.want = 0; /* a missed Hold change: unlock now */
        if (lock.shown && lock.locked_screen)
            unlock_screen(1);
    }
    if (lock.shown)
        refresh();
    rearm();
}

/* ---- Sleep ------------------------------------------------------------ */


/* The iPod's idle and requested sleep calls (core sites, shared with the
 * core's own settings flush). The timer stops before the iPod sleeps and
 * starts again once it is awake, so nothing of the lock screen runs while it
 * sleeps or can bear on when it sleeps. The mode goes in and the wake flags
 * come back untouched, as the firmware notes ask. */
static uint32_t on_sleep(uint32_t mode, const void *next)
{
    log_event(EV_SLEEP, mode);
    /* Nothing of Lock Screen stays armed into sleep: a native timer firing
     * would wake the iPod in the background, and it then skipped turning
     * the light on at unlock (hold Play to sleep, Hold on, Hold off). */
    rv_timer_cancel(self, &lock.watch);
    rv_timer_cancel(self, &lock.pending);
    rv_timer_cancel(self, &lock.unlock);
    rv_timer_cancel(self, &lock.drop);
    rv_timer_cancel(self, &lock.wake);
    lock.asleep = 1;
    lock.sleeps++;
    uint32_t flags = rv_hook_next(next, mode, 0, 0, 0, 0, 0);
    lock.asleep = 0;
    log_event(EV_WOKE, flags);
    lock.woke_us = Clock_GetMicroseconds();
    if (!lock.woke_us)
        lock.woke_us = 1; /* 0 means never */
    rearm();
    return flags;
}

/* ---- Yielding to the iPod -------------------------------------------- */

/* The iPod brings its own screens forward under Hold (Now Playing, its idle
 * clock, or the stack rebuilt after sleep). Its brightness, refresh and
 * sleep behaviour must stay stock, so the lock screen yields: it never
 * reopens or pushes itself back, and once covered its timer stops and it
 * draws nothing until it is on top again. Unlocking still closes it.
 *
 * Covering is noticed on the wakes the timer makes anyway (no extra wakes):
 * each asks the Navigator whether the lock screen is still on top. Returns 1
 * when it isn't. */
enum { NOW_PLAYING_SCREEN = 0x0dad096c, MAX_REOPENS = 2 };

static int near_wake(void);
static int video_playing(void);

static int yield_if_covered(void)
{
    void *top = navigator_top();
    if (!top || top == lock.controller)
        return 0;
    uint32_t id = screen_id(top);
    if (!lock.covered)
        log_event2(EV_COVERED, 0, id);
    lock.covered = 1;
    rv_timer_cancel(self, &lock.wake);
    /* Locked from a menu, the iPod brings Now Playing forward after a while
     * (stock). While Hold stays on, the lock screen comes back on top of it:
     * once per jump, at most MAX_REOPENS per lock, never near sleep or over a
     * video. The covered one stays under Now Playing and closes itself when
     * it is on top again (draw); nothing ever closes a screen below another. */
    /* Seen on top twice in a row: the iPod has finished bringing it in. */
    int settled = id == NOW_PLAYING_SCREEN && lock.np_seen;
    lock.np_seen = id == NOW_PLAYING_SCREEN;
    if (settled && lock.want && lock.locked_screen && !lock.stale &&
        lock.reopens < MAX_REOPENS && !lock.asleep && !near_wake() &&
        HoldSwitch_GetLogicalState() && !video_playing()) {
        void *covered = lock.controller;
        lock.reopens++;
        int result = rv_ui_push(self, "lock", (void *)1);
        log_event(EV_PUSH, (uint32_t)result);
        if (result == RV_OK)
            lock.stale = covered;
    }
    return 1;
}

/* Hold handling around sleep: see apply(). */

/* After locking, the iPod brings Now Playing forward within a few seconds
 * when locked from a menu. A short, bounded check catches it: once a second
 * for WATCH_CHECKS seconds after the lock screen opens by Hold, then never
 * again for that screen. Each check is one Navigator lookup. */
enum { WATCH_MS = 1000, WATCH_CHECKS = 10 };

static void watch(void *arg)
{
    (void)arg;
    lock.watch = NULL; /* a one-shot timer ends by itself */
    if (!lock.shown || !lock.want || lock.asleep)
        return;
    /* Reopened: its opened() starts a new window. Covered but not reopened
     * yet (just woke, say): keep checking for the rest of this one. */
    if (yield_if_covered() && !(lock.shown && lock.covered && !lock.stale))
        return;
    if (--lock.watch_left > 0)
        lock.watch = rv_timer_start(self, WATCH_MS, 0, watch, NULL);
}

static void start_watch(void)
{
    rv_timer_cancel(self, &lock.watch);
    lock.watch_left = WATCH_CHECKS;
    lock.watch = rv_timer_start(self, WATCH_MS, 0, watch, NULL);
}

/* A sleep call returned within WAKE_QUIET_US. */
static int near_wake(void)
{
    return lock.woke_us && Clock_GetMicroseconds() - lock.woke_us < WAKE_QUIET_US;
}

/* Unlocking closes the lock screen on top and any stale one under Now
 * Playing. */
/* Unlocking closes the lock screen on top, and only that: never a screen
 * below another. Closing the stale one while it sat under Now Playing left
 * the iPod's screen stack pointing at freed memory (0.4.6: a DATA ABORT in
 * the firmware when the iPod tore the stack down for disk mode). The stale
 * one closes itself once it is on top again (see draw). */
static void close_all(int late)
{
    log_event(EV_POP, (uint32_t)late);
    lock.popping = 1;
    if (lock.shown)
        rv_ui_pop(self);
    lock.popping = 0;
    lock.stay = 0;
}

/* Playing, from the player's state byte: MediaPlayer_PlayIndex and resume
 * store 1, pause 2, MediaPlayer_Stop 0 (MediaPlayer_IsStopped tests 0). */
enum { MediaPlayer_state = 0x93d, PLAYER_PLAYING = 1 };

static int player_playing(void)
{
    void *player = MediaPlayer_GetInstance();
    return player && RV_FIELD(player, MediaPlayer_state, uint8_t) == PLAYER_PLAYING;
}

/* Unlocking: while music plays and Stay While Playing is on, the lock screen
 * stays (lit by Light on Unlock) until the wheel turns; otherwise it closes. */
static void unlock_screen(int late)
{
    if (setting(KEY_STAY) && player_playing() && lock.shown && lock.locked_screen &&
        navigator_top() == lock.controller) {
        if (!lock.stay)
            log_event(EV_STAY, 0);
        lock.stay = 1;
        return;
    }
    close_all(late);
}

/* ---- Drawing ---------------------------------------------------------- */

/* The stale lock screen is the top screen again (Menu on Now Playing after
 * unlocking): close it now that closing is safe. If Hold is on again, keep
 * it as the lock screen instead. */
static void drop_stale(void *arg)
{
    (void)arg;
    lock.drop = NULL; /* a one-shot timer ends by itself */
    if (!lock.stale || lock.asleep || navigator_top() != lock.stale)
        return;
    if (HoldSwitch_GetLogicalState() && !lock.shown) {
        /* Locked again: this one becomes the lock screen. */
        lock.controller = lock.stale;
        lock.stale = NULL;
        lock.shown = 1;
        lock.locked_screen = 1;
        lock.covered = 0;
        lock.want = 1;
        rv_ui_invalidate(self, NULL);
        rearm();
        return;
    }
    lock.popping = 1;
    rv_ui_pop(self); /* the top extension screen: the stale one */
    lock.popping = 0;
}

/* A lock screen drawn while Hold is off: its unlock was skipped around sleep
 * (or missed). Close it, outside the draw. */
static void late_unlock(void *arg)
{
    (void)arg;
    lock.unlock = NULL; /* a one-shot timer ends by itself */
    if (!lock.shown || !lock.locked_screen || lock.asleep || HoldSwitch_GetLogicalState())
        return;
    if (near_wake()) {
        /* Just back from a sleep call: try again once that moment is over. */
        uint32_t since = Clock_GetMicroseconds() - lock.woke_us;
        uint32_t left = since < WAKE_QUIET_US ? (WAKE_QUIET_US - since) / 1000 : 0;
        lock.unlock = rv_timer_start(self, left + 50, 0, late_unlock, NULL);
        return;
    }
    lock.want = 0;
    unlock_screen(1);
}

static void draw(const struct rv_context *ctx, int width,
                 int height)
{
    if (lock.stale && ctx->controller == lock.stale) {
        /* Back on top: show nothing of the old lock screen, then close it. */
        struct rv_rect all = {0, 0, (int16_t)width, (int16_t)height};
        rv_gfx_fill(&all, rv_gfx_color(RV_COLOR_BACKGROUND));
        if (!lock.drop)
            lock.drop = rv_timer_start(self, 1, 0, drop_stale, NULL);
        return;
    }
    struct lock_view v = {
        .title = lock.title,
        .artist = lock.artist,
        .position = lock.position,
        .duration = lock.duration,
        .hint = ctx->arg ? "Switch Hold off to unlock" : "Preview: press Menu to close",
        .style = setting(KEY_STYLE),
        .color = setting(KEY_INK),
        .background = setting(KEY_BACKGROUND),
        .hours24 = setting(KEY_CLOCK) == 1,
        .date = setting(KEY_DATE),
        .seconds = setting(KEY_SECONDS),
        .now_playing = setting(KEY_NOW_PLAYING),
        .progress = setting(KEY_PROGRESS),
        .artwork = setting(KEY_ARTWORK),
        .art = art_bitmap(),
        .hue = setting(KEY_HUE),
        .saturation = setting(KEY_SATURATION),
        .brightness = setting(KEY_BRIGHTNESS),
    };
    if (lock.covered) {
        log_event(EV_UNCOVERED, 0);
        lock.covered = 0; /* drawn again: back on top */
        rearm();
    }
    if (lock.locked_screen && !lock.stay && !lock.unlock && !HoldSwitch_GetLogicalState())
        lock.unlock = rv_timer_start(self, HOLD_SETTLE_MS, 0, late_unlock, NULL);
    read_time(&v.now);
    struct rgb theme;
    lock.theme_seen = lock_theme_accent(&theme) ? 2 : 1;
    struct lock_areas areas;
    lock_draw(width, height, &v, &areas);
    lock.minute = v.now.minute;
    lock.second = v.now.second;
    lock.elapsed = (int)(lock.position / 1000);
}

/* Keys go to the system: while locked it ignores them, and in the preview
 * Menu closes the screen. */
/* Stay While Playing: the first wheel turn closes the lock screen and is
 * swallowed with any turn until it has closed, so nothing underneath moves.
 * Closing waits a millisecond, outside the input callback. */
static void leave(void *arg)
{
    (void)arg;
    lock.leave = NULL; /* a one-shot timer ends by itself */
    if (lock.stay && lock.shown && navigator_top() == lock.controller)
        close_all(0);
}

/* Keys go to the system: while locked it ignores them, in the preview Menu
 * closes the screen, and while staying after unlock buttons work as usual
 * (Menu closes it). Only the wheel is taken, to leave. */
static int input(const struct rv_context *ctx, const struct rv_input *in)
{
    (void)ctx;
    if (lock.stay && in->kind == RV_INPUT_WHEEL) {
        if (!lock.leave)
            lock.leave = rv_timer_start(self, 1, 0, leave, NULL);
        return 1;
    }
    return 0;
}

static void opened(const struct rv_context *ctx)
{
    lock.shown = 1;
    lock.locked_screen = ctx->arg != NULL;
    log_event(EV_OPENED, lock.locked_screen);
    lock.controller = ctx->controller;
    lock.covered = 0;
    lock.np_seen = 0;
    lock_screen_id = screen_id(ctx->controller);
    if (lock.locked_screen)
        start_watch();
    read_track(1);
    lock.last_position = lock.position;
    lock.moving = 1; /* until a wake shows the position standing still */
    /* The player's copy of the cover costs a lookup and a 32 x 32 scale:
     * take it now, so it is in the first frame. */
    update_art();
    rearm();
}

static void closed(const struct rv_context *ctx)
{
    if (lock.stale && ctx->controller == lock.stale) {
        log_event(EV_CLOSED, lock.popping);
        lock.stale = NULL; /* the one left under Now Playing */
        return;
    }
    log_event(EV_CLOSED, lock.popping);
    rv_timer_cancel(self, &lock.watch);
    rv_timer_cancel(self, &lock.drop);
    lock.shown = 0;
    lock.locked_screen = 0;
    lock.controller = NULL;
    lock.covered = 0;
    rv_timer_cancel(self, &lock.unlock);
    rv_timer_cancel(self, &lock.leave);
    lock.stay = 0; /* the cover stays for the next lock during this song */
    rearm(); /* stops the timer */
}

/* ---- Hold ------------------------------------------------------------- */

/* A Hold change while the iPod sleeps wakes its processor only to note it;
 * stock then sleeps again without touching the screen. Pushing or popping
 * the lock screen then left the screen dead on the next real wake (hold
 * Play, Hold on, Hold off). So a change is acted on HOLD_SETTLE_MS later,
 * and only if no sleep call ran in between and none had returned within
 * WAKE_QUIET_US before it. A skipped lock just shows the stock lock; a
 * skipped unlock is caught the next time the lock screen is drawn. */

static void apply(void *arg)
{
    (void)arg;
    lock.pending = NULL; /* a one-shot timer ends by itself */
    if (lock.asleep || lock.sleeps != lock.hold_sleeps || lock.hold_near_wake) {
        log_event(EV_SKIP, lock.asleep                       ? SKIP_ASLEEP
                           : lock.sleeps != lock.hold_sleeps ? SKIP_SLEPT
                                                             : SKIP_NEAR_WAKE);
        return; /* around sleep: leave the screen to the iPod */
    }
    if (lock.want) {
        lock.reopens = 0;
        lock.stay = 0; /* locked again: it is the lock screen once more */
        if (lock.shown)
            log_event(EV_SKIP, SKIP_SHOWN);
        else if (video_playing())
            log_event(EV_SKIP, SKIP_VIDEO);
        else
            log_event(EV_PUSH, (uint32_t)rv_ui_push(self, "lock", (void *)1));
    } else {
        if ((lock.shown && lock.locked_screen) || lock.stale)
            unlock_screen(0); /* closing stops the timer */
    }
}

/* Light on Unlock. Apple's unlock (SystemUI_HandleHoldChange) restarts the
 * idle timer and posts PowerController event 17, which the PowerController's
 * transition table ignores in its light-off states. So unlocking while music
 * plays (the iPod stays awake) leaves the light off, on stock too. A button
 * press posts event 22 (PowerController_ObserveInput), which those states
 * answer by lighting the screen and restarting the backlight timer. Posting
 * 22 after the unlock does the same as touching a button, for power only: no
 * key reaches any screen, and the light goes off again on its usual timer.
 * Skipped when a game holds the wheel (the flag Apple's unlock checks) and
 * around sleep, where waking already lights the screen. */
enum { POWER_EVENT_INPUT = 22 };

static void light_on_unlock(void)
{
    if (!setting(KEY_UNLOCK_LIGHT) || lock.asleep || near_wake())
        return;
    void *power = PowerController_Get();
    if (!power || RV_FIELD(power, PowerController_claims_wheel_events, uint8_t))
        return;
    PowerController_PostEvent(power, POWER_EVENT_INPUT);
    log_event(EV_LIGHT, 0);
}

static uint32_t on_hold(uint32_t system, uint32_t locked, const void *next)
{
    uint32_t result = rv_hook_next(next, system, locked, 0, 0, 0, 0);
    if (!locked)
        light_on_unlock();
    lock.want = locked != 0;
    log_event2(EV_HOLD, lock.want, screen_id(navigator_top()));
    lock.hold_sleeps = lock.sleeps;
    lock.hold_near_wake = lock.asleep || near_wake();
    /* The latest change wins: restart the settle wait. */
    rv_timer_cancel(self, &lock.pending);
    if (lock.hold_near_wake) {
        /* The iPod is asleep or only just woke to note the switch: start
         * nothing, so it goes back to sleep and wakes exactly as stock. A
         * lock screen still open when Hold went off closes on its next draw
         * (late unlock). */
        log_event(EV_SKIP, SKIP_NEAR_WAKE);
        return result;
    }
    lock.pending = rv_timer_start(self, HOLD_SETTLE_MS, 0, apply, NULL);
    return result;
}

/* Bound at run time, not in the descriptor, so the On/Off setting can take
 * them away without a restart: RepriseOS starts every installed extension at
 * boot and has no switch of its own to stop one. */
static const struct rv_hook hooks[] = {
    RV_HOOK_FILTER(RV_SITE_SystemUI_HandleHoldChange_call, on_hold),
    RV_HOOK_FILTER(RV_SITE_Sleep_Idle_call, on_sleep),
    RV_HOOK_FILTER(RV_SITE_Sleep_Request_call, on_sleep),
};
enum { HOOK_COUNT = sizeof hooks / sizeof hooks[0] };
static uint8_t bound[HOOK_COUNT];

/* On: bind the hooks. Off: stop everything at once (no restart), so Hold
 * and sleep reach the iPod untouched; only the code in memory and this
 * Settings page remain, to turn it back on. */
static void set_enabled(int on)
{
    if (on) {
        for (unsigned i = 0; i < HOOK_COUNT; i++)
            if (!bound[i])
                bound[i] = rv_hook_bind(self, &hooks[i]) == RV_OK;
        return;
    }
    lock.want = 0;
    rv_timer_cancel(self, &lock.pending);
    rv_timer_cancel(self, &lock.watch);
    rv_timer_cancel(self, &lock.unlock);
    /* Close the lock screen only while it is the top screen (closing one with
     * another above it corrupts the iPod's screen stack); a covered or stale
     * one closes itself once it is on top again (draw). */
    if (lock.shown && lock.locked_screen && navigator_top() == lock.controller) {
        lock.popping = 1;
        rv_ui_pop(self);
        lock.popping = 0;
    }
    for (unsigned i = 0; i < HOOK_COUNT; i++)
        if (bound[i]) {
            rv_hook_unbind(self, &hooks[i]);
            bound[i] = 0;
        }
    lock.asleep = 0;
}

static void setting_changed(uint16_t key)
{
    if (key == KEY_ENABLED || key == RV_SETTING_KEY_ALL)
        set_enabled(setting(KEY_ENABLED));
    /* Before 0.8 the colour was KEY_COLOR, Neutral first. A colour chosen
     * there moves to KEY_INK once (one place later, after Match Theme). */
    if (key == RV_SETTING_KEY_ALL && setting(KEY_COLOR) > 0) {
        int old = setting(KEY_COLOR);
        rv_setting_set_int(self, KEY_COLOR, 0);
        rv_setting_set_int(self, KEY_INK, old + 1);
    }
    /* Rows that only matter with another setting on, and the summaries in
     * the panes, follow the change. */
    rv_ui_refresh(self, NULL);
}

/* ---- Artwork Details -------------------------------------------------- */

/* Read-only: what the last cover ask recorded (art_diagnostics), so a
 * device shows where artwork stops. Nothing here calls the player. */
enum { DETAIL_ROWS = 4, DETAIL_TEXT = 56 };
static char detail_text[DETAIL_ROWS][DETAIL_TEXT];

static uint32_t detail_count(const struct rv_context *ctx)
{
    (void)ctx;
    return DETAIL_ROWS;
}

static const char *detail_row(const struct rv_context *ctx, uint32_t index,
                              const char **detail)
{
    (void)ctx;
    const struct art_diag *d = art_diagnostics();
    char *t = detail_text[index < DETAIL_ROWS ? index : 0];
    const uint32_t *w = d->words;
    *detail = t;
    t[0] = 0;
    if (!d->attempted && index == 0) {
        rv_copy_utf8(t, DETAIL_TEXT, setting(KEY_ARTWORK)
                                         ? "Not tried: open the lock screen with a song"
                                         : "Not tried: Artwork is off");
        return "Result";
    }
    switch (index) {
    case 0:
        rv_format(t, DETAIL_TEXT, "%s (ask %d)", d->step ? d->step : "Stopped early",
                  d->attempts);
        return "Result";
    case 1:
        rv_format(t, DETAIL_TEXT, "%08lX%08lX", (unsigned long)(d->id >> 32),
                  (unsigned long)d->id);
        return "Song ID";
    case 2:
        if (!d->available)
            rv_copy_utf8(t, DETAIL_TEXT, "none");
        else
            rv_format(t, DETAIL_TEXT, "%lux%lu, row %lu, format %lX", (unsigned long)w[2],
                      (unsigned long)w[3], (unsigned long)w[4],
                      (unsigned long)(w[9] & 0xffff));
        return "Player cover";
    default:
        rv_format(t, DETAIL_TEXT, "%08lX %08lX %08lX %08lX", (unsigned long)w[0],
                  (unsigned long)w[1], (unsigned long)w[5], (unsigned long)w[8]);
        return "Player words 0, 1, 5, 8";
    }
}

/* ---- Lock Events page ------------------------------------------------- */

static char event_label[LOG_SIZE][40], event_when[LOG_SIZE][24];

static uint32_t event_rows(const struct rv_context *ctx)
{
    (void)ctx;
    return event_count < LOG_SIZE ? event_count : LOG_SIZE;
}

/* Known screens by name, others as their resource ID. */
static const char *screen_name(uint32_t id, char out[16])
{
    if (id == 0x0dad096c)
        return "Now Playing";
    if (id == 0x0dad07e9)
        return "Songs";
    if (id == lock_screen_id && id)
        return "Lock Screen";
    rv_format(out, 16, "%08lX", (unsigned long)id);
    return out;
}

/* Row 0 is the newest event. */
static const char *event_row(const struct rv_context *ctx, uint32_t index,
                             const char **detail)
{
    (void)ctx;
    if (index >= LOG_SIZE || index >= event_count) {
        *detail = NULL;
        return "";
    }
    unsigned i = (event_count - 1 - index) % LOG_SIZE;
    char *t = event_label[index], *w = event_when[index];
    char name[16];
    uint32_t a = events[i].a;
    switch (events[i].kind) {
    case EV_HOLD:
        rv_format(t, sizeof event_label[0], "%s (on %s)", a ? "Hold on" : "Hold off",
                  screen_name(events[i].b, name));
        break;
    case EV_PUSH:
        if (a == RV_OK)
            rv_copy_utf8(t, sizeof event_label[0], "Opening lock screen");
        else
            rv_format(t, sizeof event_label[0], "Open failed (%lu)", (unsigned long)a);
        break;
    case EV_POP:
        rv_copy_utf8(t, sizeof event_label[0], a ? "Late unlock" : "Unlocking");
        break;
    case EV_SKIP:
        rv_format(t, sizeof event_label[0], "Skipped: %s",
                  a < sizeof skip_names / sizeof skip_names[0] ? skip_names[a] : "?");
        break;
    case EV_OPENED:
        rv_copy_utf8(t, sizeof event_label[0], a ? "Opened (Hold)" : "Opened (Preview)");
        break;
    case EV_CLOSED:
        rv_copy_utf8(t, sizeof event_label[0],
                     a ? "Closed by Lock Screen" : "Closed by the iPod");
        break;
    case EV_COVERED:
        rv_format(t, sizeof event_label[0], "Covered by %s",
                  screen_name(events[i].b, name));
        break;
    case EV_UNCOVERED:
        rv_copy_utf8(t, sizeof event_label[0], "Back on top");
        break;
    case EV_SLEEP:
        rv_copy_utf8(t, sizeof event_label[0],
                     a ? "iPod sleeping (requested)" : "iPod sleeping (idle)");
        break;
    case EV_STAY:
        rv_copy_utf8(t, sizeof event_label[0], "Staying until the wheel turns");
        break;
    case EV_LIGHT:
        rv_copy_utf8(t, sizeof event_label[0], "Light on Unlock");
        break;
    case EV_ART:
        rv_format(t, sizeof event_label[0], "Cover %s in %lu ms",
                  events[i].b ? "loaded" : "not found", (unsigned long)a);
        break;
    default:
        rv_format(t, sizeof event_label[0], "iPod woke (%08lX)", (unsigned long)a);
        break;
    }
    uint32_t ago = Clock_GetMicroseconds() / 1000u - events[i].ms;
    rv_format(w, sizeof event_when[0], "%lu.%lu s ago", (unsigned long)(ago / 1000),
              (unsigned long)(ago % 1000 / 100));
    *detail = w;
    return t;
}

/* ---- Declarations ----------------------------------------------------- */

/* Clock Color's Match Theme: what the last lock screen drawn saw of the
 * theme (the colour roles can only be read while drawing). Other colours show
 * their name. */
static const char *ink_caption(const struct rv_context *ctx, uint32_t value)
{
    (void)ctx;
    if (value == COLOR_CUSTOM)
        return "Mixed by You";
    if (value != COLOR_THEME)
        return NULL;
    switch (lock.theme_seen) {
    case 2:
        return "Following Your Theme";
    case 1:
        return "No Theme: Like Neutral";
    default:
        return "Open Preview to Check";
    }
}

/* ---- Settings > Appearance > Lock Screen ---------------------------------- */

/* Summaries for the main page's panes. UI task only. */
static char summary[48];

static const char *clock_summary(const struct rv_context *ctx)
{
    (void)ctx;
    int style = rv_clamp(setting(KEY_STYLE), 0, STYLE_COUNT - 1);
    rv_format(summary, sizeof summary, "%s, %s", style_labels[style],
              clock_labels[setting(KEY_CLOCK) == 1]);
    return summary;
}

static const char *colors_summary(const struct rv_context *ctx)
{
    (void)ctx;
    int ink = rv_clamp(setting(KEY_INK), 0, COLOR_COUNT - 1);
    int back = rv_clamp(setting(KEY_BACKGROUND), 0, BACKGROUND_COUNT - 1);
    rv_format(summary, sizeof summary, "%s, %s", color_labels[ink], background_labels[back]);
    return summary;
}

static const char *song_summary(const struct rv_context *ctx)
{
    (void)ctx;
    if (!setting(KEY_NOW_PLAYING))
        return "Song Hidden";
    rv_format(summary, sizeof summary, "Song%s%s", setting(KEY_ARTWORK) ? ", Cover" : "",
              setting(KEY_PROGRESS) ? ", Bar" : "");
    return summary;
}

static const char *unlock_summary(const struct rv_context *ctx)
{
    (void)ctx;
    int light = setting(KEY_UNLOCK_LIGHT), stay = setting(KEY_STAY);
    return light && stay ? "Lights Up and Stays"
           : light       ? "Lights Up"
           : stay        ? "Stays While Playing"
                         : "Closes at Once";
}

#define ICON RV_BITMAP("settings-lock-screen")

/* The switch and a preview, then one short page per part of the screen,
 * then what happens on unlock, and the diagnostics last. */
static const struct rv_row rows[] = {
    RV_ROW_SETTING("Lock Screen", KEY_ENABLED),
    RV_ROW_PUSH("Preview", "lock"),
    RV_ROW_PUSH("Clock", "clock"),
    RV_ROW_PUSH("Colors", "colors"),
    RV_ROW_PUSH("Now Playing", "song"),
    RV_ROW_PUSH("Unlocking", "unlocking"),
    RV_ROW_PUSH("Diagnostics", "diagnostics"),
};
static const struct rv_pane panes[] = {
    {.caption_setting = KEY_ENABLED, .bitmap = ICON},
    {.caption = "See It Without Locking", .bitmap = ICON},
    {.caption_text = clock_summary, .bitmap = ICON},
    {.caption_text = colors_summary, .bitmap = ICON},
    {.caption_text = song_summary, .bitmap = ICON},
    {.caption_text = unlock_summary, .bitmap = ICON},
    {.caption = "Artwork and Lock Events", .bitmap = ICON},
};

static const struct rv_row clock_rows[] = {
    RV_ROW_SETTING("Style", KEY_STYLE),
    RV_ROW_SETTING("Time Format", KEY_CLOCK),
    RV_ROW_SETTING("Seconds", KEY_SECONDS),
    RV_ROW_SETTING("Date", KEY_DATE),
};
static const struct rv_pane clock_panes[] = {
    {.caption_setting = KEY_STYLE, .bitmap = ICON},
    {.caption_setting = KEY_CLOCK, .bitmap = ICON},
    {.caption = "Small Seconds or a Hand", .bitmap = ICON},
    {.caption = "Weekday, Day and Month", .bitmap = ICON},
};

enum { COLOR_ROW_INK, COLOR_ROW_MIX, COLOR_ROW_BACKGROUND };
static const struct rv_row color_rows[] = {
    [COLOR_ROW_INK] = RV_ROW_SETTING("Clock Color", KEY_INK),
    [COLOR_ROW_MIX] = RV_ROW_PUSH("Mix Custom Color", "custom"),
    [COLOR_ROW_BACKGROUND] = RV_ROW_SETTING("Background", KEY_BACKGROUND),
};
static const struct rv_pane color_panes[] = {
    [COLOR_ROW_INK] = {.caption_setting = KEY_INK, .bitmap = ICON},
    [COLOR_ROW_MIX] = {.caption = "Hue, Saturation, Brightness", .bitmap = ICON},
    [COLOR_ROW_BACKGROUND] = {.caption_setting = KEY_BACKGROUND, .bitmap = ICON},
};

/* Mix Custom Color shows while Clock Color is Custom. */
static int color_row_shown(const struct rv_context *ctx, uint32_t row)
{
    (void)ctx;
    return row != COLOR_ROW_MIX || setting(KEY_INK) == COLOR_CUSTOM;
}

enum { SONG_ROW_SHOW, SONG_ROW_ARTWORK, SONG_ROW_PROGRESS };
static const struct rv_row song_rows[] = {
    [SONG_ROW_SHOW] = RV_ROW_SETTING("Show Song", KEY_NOW_PLAYING),
    [SONG_ROW_ARTWORK] = RV_ROW_SETTING("Artwork", KEY_ARTWORK),
    [SONG_ROW_PROGRESS] = RV_ROW_SETTING("Progress Bar", KEY_PROGRESS),
};
static const struct rv_pane song_panes[] = {
    [SONG_ROW_SHOW] = {.caption = "Title and Artist", .bitmap = ICON},
    [SONG_ROW_ARTWORK] = {.caption = "The Album Cover", .bitmap = ICON},
    [SONG_ROW_PROGRESS] = {.caption = "Time Played and Left", .bitmap = ICON},
};

/* Artwork and Progress Bar show while Show Song is on. */
static int song_row_shown(const struct rv_context *ctx, uint32_t row)
{
    (void)ctx;
    return row == SONG_ROW_SHOW || setting(KEY_NOW_PLAYING);
}

static const struct rv_row unlocking_rows[] = {
    RV_ROW_SETTING("Light on Unlock", KEY_UNLOCK_LIGHT),
    RV_ROW_SETTING("Stay While Playing", KEY_STAY),
};
static const struct rv_pane unlocking_panes[] = {
    {.caption = "Turns the Screen Light On", .bitmap = ICON},
    {.caption = "Until the Wheel Turns", .bitmap = ICON},
};

static const struct rv_row diagnostics_rows[] = {
    RV_ROW_PUSH("Artwork Details", "art-details"),
    RV_ROW_PUSH("Lock Events", "lock-events"),
};
static const struct rv_pane diagnostics_panes[] = {
    {.caption = "What the Player Returned", .bitmap = ICON},
    {.caption = "Hold, Sleep and Covering", .bitmap = ICON},
};

static const struct rv_screen screens[] = {
    RV_SCREEN_LIST_PANES("settings", "Lock Screen", rows, panes),
    RV_SCREEN_LIST_PANES("clock", "Clock", clock_rows, clock_panes),
    RV_SCREEN_LIST_PANES("colors", "Colors", color_rows, color_panes,
                         .list.available = color_row_shown),
    RV_SCREEN_LIST_PANES("song", "Now Playing", song_rows, song_panes,
                         .list.available = song_row_shown),
    RV_SCREEN_LIST_PANES("unlocking", "Unlocking", unlocking_rows, unlocking_panes),
    RV_SCREEN_LIST_PANES("diagnostics", "Diagnostics", diagnostics_rows, diagnostics_panes),
    RV_SCREEN_CANVAS("lock", "Locked", draw, input, .opened = opened,
                     .closed = closed),
    RV_SCREEN_DYNAMIC_LIST("art-details", "Artwork Details", detail_count, detail_row,
                           .layout = RV_LAYOUT_FULL, .dynamic.detail = RV_DETAIL_BELOW),
    RV_SCREEN_DYNAMIC_LIST("lock-events", "Lock Events", event_rows, event_row,
                           .layout = RV_LAYOUT_FULL, .dynamic.detail = RV_DETAIL_BELOW,
                           .dynamic.empty = "Nothing yet: lock and unlock first"),
};

/* Settings > Appearance > Lock Screen, after Appearance's own rows. Without
 * the Appearance extension (removed, or failed to start) the row falls back
 * to Settings, after Date & Time. */
static const struct rv_menu_entry entries[] = {
    RV_MENU_ENTRY(RV_MENU_SETTINGS, RV_SETTINGS_DATE_TIME,
                  RV_ROW_PUSH("Lock Screen", "settings"),
                  .pane = RV_PANE(.bitmap = ICON, .caption_setting = KEY_ENABLED),
                  .host = "appearance", .host_screen = "appearance"),
};

static void unload(void)
{
    rv_timer_cancel(self, &lock.wake);
    rv_timer_cancel(self, &lock.unlock);
    rv_timer_cancel(self, &lock.pending);
    rv_timer_cancel(self, &lock.watch);
    rv_timer_cancel(self, &lock.drop);
    art_stop();
}

static const struct rv_descriptor extension = {
    .size = sizeof extension,
    RV_SETTINGS(settings),
    .setting_changed = setting_changed,
    RV_SCREENS(screens),
    RV_ENTRIES(entries),
    .unload = unload,
};

const struct rv_descriptor *rv_module_entry(rv_extension_handle handle)
{
    self = handle;
    return &extension;
}
