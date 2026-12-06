#pragma once

#include <clock_logic.h>
#include <stddef.h>
#include <stdint.h>

// The graphics of one layout size: 1-bit PNGs for "0"-"9" and ":" (see scripts/clock/clock_digits.py)
struct ClockDigitSet {
  int digit_w, colon_w, h;
  const uint8_t *png[11];
  size_t len[11];
};

// The layout of the clock for a layout mode on this panel
ClockLayout clock_render_layout(ClockLayoutMode mode);

// Draws the cells in `mask` of `face` into the frame buffer in its current bit depth, each on white.
// With `fill_area` the whole clock area is painted white first.
void clock_render_face(ClockLayoutMode mode, const ClockFace &face, uint8_t mask, bool fill_area);

// Shows `face` changed from `old_face` by a partial (non-flashing) update of the changed cells
bool clock_render_partial(ClockLayoutMode mode, const ClockFace &old_face, const ClockFace &face);

// Repaints the whole clock area by a partial update, whatever is on the panel there now
bool clock_render_area(ClockLayoutMode mode, const ClockFace &face);

// Shows only the clock, white around it, with a full (flashing) refresh that clears ghosting
bool clock_render_full(ClockLayoutMode mode, const ClockFace &face);
