#pragma once

// The clock firmware (CLOCK_MODE): a clock that wakes every minute and partially redraws the digits
// that changed. Every quarter hour it goes online: in the full screen layout only to sync the time,
// in the quadrant layout also to fetch the server's next image, with the clock drawn over its upper
// left quadrant. Holding the middle of the touch bar switches between the layouts.
//
// The hooks below are the only places the clock touches the upstream firmware.

#ifdef CLOCK_MODE

#include <stdint.h>
#include <wake_init.h>

#ifndef CLOCK_DEFAULT_TZ
#define CLOCK_DEFAULT_TZ "CET-1CEST,M3.5.0,M10.5.0/3" // Europe/Berlin
#endif

#define PREFERENCES_CLOCK_LAYOUT  "clock_layout"
#define PREFERENCES_CLOCK_TZ      "clock_tz"
#define PREFERENCES_CLOCK_THEME   "clock_theme"   // ClockTheme: 0 dark, 1 light
#define PREFERENCES_CLOCK_BATTERY "clock_battery" // bool: the battery icon in the clock area

// After the board hardware started (bl_init): wakes that need no network end here, in deep sleep
void clock_wake(const WakeContext &wake);

// Before the time sync of an online wake: sync now, not once a day
void clock_before_time_sync(void);

// Whether this online wake fetches the server's screen (the quadrant layout) or only syncs the time
bool clock_fetches_screen(void);

// At the end of an online wake, before the sleep: brings the clock on screen up to date
void clock_finish_wake(void);

// display_show_image, after the image is drawn and before the panel refreshes: draws the clock over it
void clock_draw_over_image(void);

// A touch bar intent (touchbar_actions): true when the clock handled it and the wake goes on as usual
bool clock_handle_touch(int intent, bool held);

// The sleep before the next wake (sleep_session): wakes just before the next minute
uint64_t clock_sleep_us(void);

#endif // CLOCK_MODE
