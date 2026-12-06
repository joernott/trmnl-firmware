#pragma once

// Hardware-free logic of the clock firmware (CLOCK_MODE): which digits to draw, where, and when to wake.
// Times are epoch seconds (UTC) unless the name says otherwise.

#include <stdint.h>

// Every time zone is offset from UTC by a whole number of quarter hours, so a UTC quarter hour is a local one
#define CLOCK_ONLINE_INTERVAL_S (15 * 60)
// Anything earlier is a clock that was never set
#define CLOCK_VALID_EPOCH 1700000000UL

enum ClockLayoutMode : uint8_t {
  CLOCK_LAYOUT_FULL = 0, // the clock fills the screen, the device only syncs the time
  CLOCK_LAYOUT_QUAD = 1, // the clock sits in the upper left quadrant, over the server's image
};

// The characters of "HH:MM": 0-1 hours, 2 the colon, 3-4 minutes
#define CLOCK_CELLS      5
#define CLOCK_CELL_COLON 2
#define CLOCK_GLYPH_COLON 10 // glyph index of the colon; 0-9 are the digits

struct ClockFace {
  uint8_t glyph[CLOCK_CELLS];
};

struct ClockRect {
  int x, y, w, h;
};

struct ClockLayout {
  ClockRect area; // the white panel the clock is drawn on
  ClockRect cell[CLOCK_CELLS];
};

// The glyphs for a local time of day
ClockFace clock_face(int hour, int minute);

// Bit n set: cell n shows a different glyph
uint8_t clock_changed_cells(const ClockFace &a, const ClockFace &b);

// The rows the cells in `mask` cover, or false when the mask is empty
bool clock_cells_rows(const ClockLayout &layout, uint8_t mask, int *first_row, int *last_row);

// Centres "HH:MM" in an area: four digit cells of digit_w, the colon cell of colon_w, all glyph_h high
ClockLayout clock_layout(const ClockRect &area, int digit_w, int colon_w, int glyph_h);

// The area of a layout mode on a screen
ClockRect clock_area(ClockLayoutMode mode, int screen_w, int screen_h);

// The start of the minute holding `epoch`
uint32_t clock_minute_start(uint32_t epoch);

// The minute to show when woken at `now`: wakes come a little early so the update lands on the minute
uint32_t clock_display_minute(uint32_t now, uint32_t early_s);

// Whether showing `minute` needs the network: a quarter hour, an unset clock, or no sync for a quarter hour
bool clock_online_due(uint32_t minute, uint32_t last_online, bool time_valid);

// Microseconds to sleep from `now_us` (epoch microseconds) so the device is awake `lead_ms` before the
// minute after `shown_minute`; online wakes (see clock_online_due) get `online_lead_ms` instead.
// Never less than min_sleep_ms.
uint64_t clock_next_sleep_us(uint64_t now_us, uint32_t shown_minute, uint32_t last_online, uint32_t lead_ms,
                             uint32_t online_lead_ms, uint32_t min_sleep_ms);

// The next minute to show after `shown_minute`, at `now` or later
uint32_t clock_next_minute(uint32_t now, uint32_t shown_minute);
