# TRMNL X clock firmware

This fork turns a TRMNL X into an e-paper clock. It is the upstream
[TRMNL firmware](https://github.com/usetrmnl/firmware) with one added build
environment, `TRMNL_X_CLOCK`. Every other environment builds the upstream
firmware unchanged.

## What it does

- **Every minute** the device wakes from deep sleep without Wi-Fi and redraws
  only the digits that changed, with a partial (non-flashing) refresh.
- **Every quarter hour** (:00, :15, :30, :45) it goes online:
  - **Full screen layout:** it syncs the time over NTP and does nothing else.
  - **Quadrant layout:** it also fetches the next screen from the server, like
    the upstream firmware, and draws the clock over the upper left quadrant of
    that image.
- **Switching layouts:** hold the middle of the touch bar. The layout is saved,
  so it survives a restart.
- **Full screen layout:** a left or right tap does nothing, because there are no
  images to page through. Once an hour the clock gets a full (flashing) refresh
  to clear ghosting. In the quadrant layout, each new image does this.
- **Menu:** a middle tap opens the upstream menu, as usual.

The time is shown as `HH:MM`, 24-hour, with a leading zero.

### Using your own server (BYOS)

Set your server in the setup portal under **Advanced → Server**. The
quadrant layout calls your server's `/api/display` every 15 minutes, exactly as
the upstream firmware does. Leave the upper left quadrant (936 × 702 px)
of your images empty, because the clock covers it with a white panel.

The clock build ignores `update_firmware` from the server, so a server that
offers the official firmware cannot replace the clock. To let the server update
the firmware, build with `-D CLOCK_ALLOW_SERVER_OTA`.

### Timezone

Set the timezone in the setup portal under **Advanced → Clock Timezone**. You can
enter a common name such as `Europe/Berlin`, or a POSIX TZ string such as
`CET-1CEST,M3.5.0,M10.5.0/3`. When the field is empty, the clock uses
`CLOCK_DEFAULT_TZ` (Europe/Berlin), which you can change in `clock.ini`.

To open the portal, choose **Settings → Wi-Fi & Settings** in the touch bar menu.

## Digit graphics

The clock draws pre-rendered graphics, one per character, and does not draw
text with a font. The graphics are 1-bit PNGs in
[assets/clock/full](assets/clock/full) (380 × 444 px) and
[assets/clock/quad](assets/clock/quad) (190 × 223 px). They are compiled into
the firmware, so a minute's update reads them from flash and never needs the
network.

To change the look, either draw new PNGs or render them from any font. Then
embed them and rebuild:

```sh
python scripts/clock/clock_digits.py render --font path/to/font.ttf   # or edit the PNGs by hand
python scripts/clock/clock_digits.py embed                            # writes src/clock/clock_digits_data.h
```

Within a size, all ten digits must have the same width and height. The colon
can be narrower, but must have the same height. The default graphics are DejaVu
Sans Condensed Bold.

## Build and flash

```sh
pio run -e TRMNL_X_CLOCK -t upload
pio test -e native                        # host tests, includes test/test_clock_logic
```

Use PlatformIO 6.1.19 (`pip install platformio==6.1.19`, as upstream's CI does) on
Python 3.10–3.13. PlatformIO 6.2 ships a SCons that this ESP32 platform cannot use yet.
Serial logs: turn on verbose logging in the setup portal (Advanced → Diagnostics).

## Keeping up with upstream

The `main` branch mirrors `usetrmnl/firmware`; never commit to it. The clock lives on the `clock` branch. To update:

```sh
scripts/clock/sync_upstream.sh            # latest upstream main
scripts/clock/sync_upstream.sh v1.8.21    # or a release tag
```

The script fast-forwards `main` and merges into `clock`. It resolves the one
conflict that comes back every time on its own: the generated setup portal page
(`lib/wificaptive/src/WifiCaptivePage.h`). It rebuilds that file from the merged
`index.html`. When upstream changes the TRMNL X's ESP-IDF configuration, the
script also copies it to `sdkconfigs/sdkconfig.TRMNL_X_CLOCK`.

The clock touches upstream code only in small hooks behind `#ifdef CLOCK_MODE`,
so merges rarely conflict anywhere else:

| File | Hook |
|---|---|
| `src/bl.cpp` | wake handling, time sync, fetching the screen only in the quadrant layout, no server OTA |
| `src/sleep_session.cpp` | sleep until just before the next minute |
| `src/display.cpp` | draw the clock over each image before the refresh |
| `src/touchbar_actions.cpp` | middle hold switches the layout |
| `lib/wificaptive/...` | timezone setting in the portal |
| `platformio.ini` | `extra_configs = clock.ini` |

Everything else is new: `src/clock/`, `include/clock_mode.h`,
`lib/trmnl/*/clock_logic.*`, `test/test_clock_logic/`, `clock.ini`,
`sdkconfigs/sdkconfig.TRMNL_X_CLOCK`, `assets/clock/`, `scripts/clock/`.

## Releases

A clock release is tagged `<upstream tag>-clock-<clock version>`, e.g.
`v1.8.20-clock-0.1.0`: the upstream release it is built on, then the clock's
own semantic version. After merging a new upstream release, tag again with the
new upstream tag and the clock version bumped as its changes warrant:

```sh
git tag -a v1.8.21-clock-0.1.1 -m "Clock 0.1.1 on upstream v1.8.21"
git push origin v1.8.21-clock-0.1.1
```

The device still reports the upstream firmware version (from `include/config.h`)
with the commit hash, so a server sees which upstream release it runs.

## How it works

- **State across deep sleep.** RTC memory holds what is on the panel: the
  layout, the time shown, the last online wake, and how long a wake takes to
  draw.
- **Minute updates.** The clock draws the old digits into FastEPD's previous
  frame and the new ones into the current frame. Then
  `partialUpdate(first_row, last_row)` drives only the pixels that differ. No
  background image is needed for this, so nothing is decoded.
- **When the clock state is unknown.** After an error screen, the menu or a
  restart, the clock repaints its whole area. In the quadrant layout this is a
  partial update with the previous frame inverted, so it does not flash. In the
  full screen layout it is a full refresh.
- **Waking on time.** The device wakes a little before the minute. It learns
  this lead from how long previous wakes took, then waits until the minute
  starts before drawing. Online wakes start 20 s early.
- **Clock drift.** The TRMNL X keeps time with the ESP32-S3's internal RC
  oscillator, which drifts. The NTP sync every 15 minutes corrects it.

## Limitations

- **Battery.** Waking every minute uses far more power than the upstream
  firmware's 15-minute refresh. Plan for USB power, or expect days to weeks
  between charges, not months.
- **Errors.** In the full screen layout, an error screen (for example "Wi-Fi
  failed") is replaced by the clock at the next minute.
- **Hardware.** Only the TRMNL X is supported, because the clock relies on
  FastEPD's partial updates and the touch bar.
