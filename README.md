# Lock Screen

A RepriseOS extension that shows a lock screen while the Hold switch is on: a clock in the
style and colour you choose, the date, and the song that plays with its progress. Switch
Hold off and you are back where you were.

Needs RepriseOS 0.5.4 or later (RVX API 2.21).

Lock Screen stays out of games and homebrew apps: Hold just locks the iPod there, as on stock.

![Eight combinations of style, colour and background](screenshots/preview.png)

*Host-rendered previews (`tools/preview.c`), not device screenshots. The text uses a
stand-in pixel font in place of the iPod's own fonts, so check type on the device.*

## Settings → Appearance → Lock Screen

Lock Screen sits in the Appearance menu, after Appearance's own rows. Without the
Appearance extension it falls back to Settings, after Date & Time.

Every row has a pane beside it, like Apple's Settings: the main page's rows sum up their page
("Segment, 12-Hour", "Match Theme, Plain", "Song, Cover, Bar"), and each choice says what it
does. Style, Time Format, Clock Color and Background open a choice screen. Rows that only matter
with another setting hide until they do: Mix Custom Color while Clock Color is Custom, Artwork and
Progress Bar while Show Song is on.

| Row | Choices |
|---|---|
| **Lock Screen** | On (default) or Off. Off takes effect at once, no restart: Lock Screen unbinds its Hold and sleep hooks and stops its timers, so the iPod behaves as if it weren't installed. Only its code in memory and this page remain, to turn it back on. |
| **Preview** | opens the lock screen without locking; Menu closes it |
| **Clock** | the page below |
| **Colors** | the page below |
| **Now Playing** | the page below |
| **Unlocking** | the page below |

**Clock**

| Row | Choices |
|---|---|
| **Style** | **Segment** (bold seven-segment), **Thin** (light seven-segment), **Dots** (5 x 7 dot matrix), **Analog** (hour ticks, minute dots, hands) |
| **Time Format** | 12-Hour ("9:41 PM", date "Friday, November 27") or 24-Hour ("21:41", "Friday 27 November") |
| **Seconds** | off by default: small seconds beside digital clocks, a second hand on Analog |
| **Date** | on or off |

**Colors**

| Row | Choices |
|---|---|
| **Clock Color** | **Match Theme** (the default: your theme's accent; with no theme, the same as Neutral; its pane says **Following Your Theme** when Appearance (a theme or an Accent) or another extension recolours the iPod, **No Theme: Like Neutral** with the stock colours, or **Open Preview to Check** until the lock screen has been shown once, since the colours can only be read while it draws), **Neutral** (the theme's text colour: black on the light theme, light grey in Dark Mode), Blue, Red, Orange, Yellow, Green, Teal, Indigo, Purple, Pink, or **Custom**. It colours the clock, and the background with Tint or Gradient |
| **Mix Custom Color** | mix any colour: Hue, Saturation and Brightness, with a live preview of your clock style. Turn the wheel to pick a field, Select to edit, Select or Menu to step back, hold Select to reset. Shows while Clock Color is Custom |
| **Background** | **Plain** (the theme's), **Tint** (washed with the colour), **Gradient** (the colour fading down), **Black** |

**Now Playing**

| Row | Choices |
|---|---|
| **Show Song** | the song's title and artist |
| **Artwork** | shows while Show Song is on; off by default: a small cover square left of the title, or a music note when the song has no cover (see below) |
| **Progress Bar** | shows while Show Song is on: the bar under the song showing how far it has played, with elapsed and remaining time |

**Unlocking**

| Row | Choices |
|---|---|
| **Light on Unlock** | On by default. Unlocking while the iPod is awake (music playing) lights the screen, as touching a button would. Stock leaves the light off in that case. |
| **Stay While Playing** | On by default. Unlocking while music plays keeps the lock screen up, lit, until the first turn of the wheel. That turn only closes it and doesn't move what's underneath. Off: unlocking always closes the lock screen at once. |

The clock and date are centred in the space above the song and grow to fill it. On Black,
dark colours are lightened so they stay readable. Long titles are cut with an ellipsis.

## How it works

| What | How |
|---|---|
| Hold | A filter on `RV_SITE_SystemUI_HandleHoldChange_call`. The tracked Ghidra analysis shows Apple calls `SystemUI_HandleHoldChange(system, locked)` on the UI thread. The filter lets Apple finish, then a 1 ms one-shot timer pushes or pops the screen outside Apple's event dispatch. This is the only hook: everything else draws on the extension's own canvas. |
| Light on Unlock | Apple's unlock restarts the idle timer and posts PowerController event 17, which the PowerController's transition table (`PowerController_Transitions`, entries of state, event, next state) ignores in its light-off states. That's why the light stays off when unlocking while music plays, on stock too (checked on Apple's firmware). A button press posts event 22 (`PowerController_ObserveInput`), which moves those states to light-on. After an unlock, Lock Screen posts 22 with `PowerController_PostEvent`: the same power signal as touching a button, with no key reaching a screen, and the light then goes off on its normal timer. Skipped in games and homebrew apps, while anything holds the wheel (`PowerController_claims_wheel_events`, which Apple's unlock also checks) and within 1.5 s of a sleep call, where waking already lights the screen. Found by disassembling `SystemUI_HandleHoldChange`, `PowerController_ObserveInput` and the transition table. |
| Hold around sleep | Sleep, wake and the backlight stay stock. Every Lock Screen timer is cancelled as the iPod enters sleep: a timer left armed woke the iPod in the background, and it then skipped turning the light on at unlock (hold Play to sleep, Hold on, Hold off; fixed in 0.4.9). A Hold change while asleep, or within 1.5 s after a sleep call, starts nothing. The first refresh after a sleep call waits at least 1.5 s, so a brief wake that sleeps again sees no Lock Screen activity. A Hold change is otherwise acted on 600 ms later, if no sleep call ran in between. (Unlocking while music plays leaves the light off on stock too: checked on Apple's firmware.) A lock screen still open after such an unlock closes on its next draw. |
| Sleep and the iPod's own screens | The iPod's sleep, brightness and refresh behaviour stays stock, playing or not. Filters on the iPod's two sleep calls (core sites, chained after the core's own settings flush) stop the lock screen's timer before sleep and restart it after, passing the mode and wake flags through untouched. When the iPod brings its own screen forward under Hold (Now Playing with its idle clock, or the stack rebuilt after sleep), the lock screen yields: it doesn't reopen or push itself back, and once covered its timer stops. Covering is noticed on wakes the timer makes anyway, by asking the iPod's Navigator which screen is on top. (A ScreenController deactivate vtable hook can't see it: RepriseOS gives extension screens a private copy of the controller vtable.) The `diagnostics` branch keeps a Diagnostics page (Artwork Details and Lock Events, a log of Hold changes, covering, skips and sleep) for chasing problems on a device. It never touches the backlight. Unlocking closes it. |
| Match Theme | Appearance (a theme or an Accent) or another extension sets RepriseOS's colour roles (`rv_ui_set_colors`), which canvases read through `rv_gfx_color`. While drawing, Lock Screen compares the highlight and accent-text roles with the core's stock values, which Appearance restores when no look is set. If they differ, it uses the accent-text role, the accent already made readable on the background. Dark Mode alone keeps the stock accent, so it counts as no theme. Nothing polls: the check is two reads in the draw that happens anyway. A colour chosen in 0.7 or earlier (the old Color setting) is moved to Clock Color once at start-up. |
| Faces | `face.c` draws every style with `rv_gfx` fills only (no bitmaps), so any size and colour works. Analog uses a 60-step Q14 sine table. |
| Layout | `screen.c` takes a `struct lock_view` (time, song, settings) and draws without firmware calls, so the host preview tool runs the real layout code. |
| Battery | One one-shot timer, running only while Hold is on or the screen is open, sleeps as long as it can (`clock_next_wake`). It wakes every second only with Seconds on; every 5 seconds while a song plays (to catch song changes and move the progress bar); otherwise, including while paused (noticed when the position stops moving), once a minute, landing on the minute change; A wake reads the clock and checks which song plays without copying its text. It redraws only when something shown changed, and always the whole canvas: on RepriseOS, `ui_invalidate_rect` repaints the whole screen but clips the canvas, which wiped everything else (0.2's seconds bug). An idle locked hour with no song shown is about 60 wakes. |
| Song | `rv_player_current` with the player locked: title, artist, `MediaItem_duration_method` (ms) and `MediaPlayer_GetPosition`. |
| Video | When a video plays, locking does not open the lock screen. The check reads `MediaRecord_media_kind` (iTunesDB video bits `0x02 | 0x20 | 0x40`). |
| Games and homebrew apps | Locking does not open the lock screen over one. Both run in the iPod's game runtime, and covering the game screen crashes the iPod. Its deactivate method (`0x08397de4`, then `0x0811a940`) calls `GamesService_StopGame` and `GamesService_AbortGame`, and `GamesService_ResetAfterGame` sets the selected game to -1. When the lock screen closes, the game screen launches the selected game again, and `GamesService_RequestSelectedGameLaunch` reads entry -1 of the games list, which nothing checks: a garbage pointer and a DATA ABORT. Lock Screen checks `PowerController_game_running`, set from the game's start to its teardown, and whether the top screen is the game screen (vtable `0x0899cc68`), for the moments on either side. Found by disassembling the stock firmware; 1.1.2 and earlier pushed over games. |
| Custom Color | The `editor` module, loaded only while that screen is open, adapted from Theme Color's editor. |
| Artwork | The cover the player already holds in RAM for Now Playing, and nothing else: no second load from the disk, no cache. `art.c` calls the player's own artwork method (MediaPlayer vtable slot `0x148`, `0x0816fe20`, which takes the player lock, checks the play queue and calls `PlaybackArtwork_GetImage` on the player's artwork session), exactly as Now Playing does (`0x081ee0b0`, format −1, the session's own: 15, 128 x 128). It returns the player's RGB565 picture: pixels, height, width, row bytes, and the pixel format as the halfword at byte 36 (`0x565`). Lock Screen box-scales it centre-cropped into its 32 x 32 square (`thumb_scale`) as the screen opens, so the cover is in the first frame; on the device the ask takes about 4 ms. If the player has no cover yet (just after a song change), it asks again every 0.5 s four times, then every 5 s ten times, then shows the music note for that song. The method is called only if the slot holds exactly that address. Built as ARM with sibling calls off, because it calls an Apple routine. |

| | |
|---|---|
| Default | off |
| Memory | about 13 KB resident (main, including the 2 KB cover square); the 8 KB editor loads only while open |
| Settings | 16 (one is the old Color, kept only to move it), on the Lock Screen page and its five sub-pages |

### Limits and things to check on a device

- **Artwork is off by default.** 0.3.0 panicked (UNDEFINED INSTRUCTION) because `art.c` (ARM)
  called `rv_canvas_bmap` (Thumb) through a linker stub the RVX loader never relocates.
  `art.c` writes the BMap header itself, and `make` fails if the linker generates any such
  stub. Until 0.9 covers were read separately through the firmware's games artwork
  library, which took over 2 s; 0.9 reads only the player's copy. The player's artwork call
  is undocumented: if Artwork misbehaves, turn it off. The `diagnostics` branch's
  Artwork Details page shows what the last ask returned.
- The video check assumes iTunesDB media-kind bits. If that's wrong, the lock screen may
  open over a video.
- Hold already on at boot doesn't open the lock screen until it is switched.
- Locked from a menu with music playing, the iPod brings Now Playing forward after a while
  (stock). While Hold stays on, the lock screen comes back on top of it, caught by a short
  check: once a second for 10 seconds after the lock screen opens by Hold, then never again
  for that screen. It does this at most
  twice per lock, never near a sleep call, and never over a video. It reopens only once Now Playing
  has been on top for two checks in a row, so never mid-transition. The covered lock screen
  stays under Now Playing. Nothing ever closes a screen that has another above it: 0.4.6 did
  that on unlock, and the iPod's stack then pointed at freed memory, which crashed with a
  DATA ABORT when it was plugged into a Mac. The covered one closes itself once it is on top
  again (Menu on Now Playing), showing a blank background for that moment. Over any other screen the iPod
  brings forward, it yields and stops its timer.
- The clock format is the extension's own setting. The SDK has no reader for the stock
  12/24-hour preference yet.
- No battery percentage: the battery reading's scale is undocumented (see Battery
  Percentage).

## Build

You need the [RepriseOS RVX SDK](https://github.com/RepriseOS/repriseos/tree/main/rvx-sdk) 2.21
(in the RepriseOS 0.5.5 release as `repriseos-rvx-sdk-2.21.0.tar.gz`),
Python 3.11+ and the Rockbox `arm-elf-eabi-` GCC 9.5.0 toolchain:

```sh
make SDK=/path/to/rvx-sdk PYTHON=python3.11 CROSS_COMPILE=arm-elf-eabi-
```

Copy `build/lock-screen.rvx` to `/Reprise/Extensions/` on the iPod, eject and restart. It
starts on. RepriseOS loads every extension in that folder at boot and has no switch of its
own to stop one while running. Use **Settings → Appearance → Lock Screen → Lock Screen: Off** to turn it
off without a restart, or remove the file and restart to unload it completely. RepriseOS
saves extension settings before the iPod sleeps or enters disk mode, so after changing one,
let the iPod sleep (or eject it) before a hard reset.

Host tests (clock, date, faces' geometry, colours, theme detection and cover scaling):

```sh
mkdir -p build && cc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -I/path/to/rvx-sdk test.c clock.c color.c shared.c thumb.c /path/to/rvx-sdk/rv_libc.c \
  -o build/test-lock-screen && build/test-lock-screen
```

Host previews (PPM files of eight combinations):

```sh
cc -std=c11 -I/path/to/rvx-sdk -I. tools/preview.c screen.c face.c clock.c color.c \
  shared.c thumb.c /path/to/rvx-sdk/rv_libc.c /path/to/rvx-sdk/rv_canvas.c \
  -o build/preview && build/preview build
```

Re-render or check the Settings icon (needs ImageMagick):

```sh
python3 assets/render.py --check
```

## Files

| File | |
|---|---|
| `main.c` | the Hold hook, settings, the Lock Screen page, the lock canvas and its timer |
| `screen.c` | the lock screen's layout and drawing, without firmware calls |
| `face.c` | the four clock faces |
| `editor.c` | the Custom Color canvas (module `editor`) |
| `clock.c` | time, date, segments, dot glyphs, analog geometry |
| `color.c` | integer HSB/RGB maths, from Theme Color |
| `shared.c` | setting keys, labels and colour presets |
| `art.c` | reads the player's cover for Now Playing and scales it into the square (ARM) |
| `thumb.c` | scales an RGB565 picture to the square, without firmware calls |
| `translations/en.toml` | the Settings pages' texts; a `translations/<tag>.toml` beside it translates them |
| `test.c` | host tests |
| `tools/preview.c` | host previews with a fake `rv_gfx` |
| `assets/` | the Settings pane icon and its render script |

## License

GPL-3.0-only, like RepriseOS and its extensions. `color.c` and the Custom Color editor come
from Theme Color. `tools/settings_icon.py` comes from
[RepriseOS/extensions](https://github.com/RepriseOS/extensions). The preview tool's
glyphs are RepriseOS's panic-screen font.
