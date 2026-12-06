#include "clock_logic.h"

ClockFace clock_face(int hour, int minute) {
  ClockFace face;
  face.glyph[0] = (uint8_t)(hour / 10);
  face.glyph[1] = (uint8_t)(hour % 10);
  face.glyph[CLOCK_CELL_COLON] = CLOCK_GLYPH_COLON;
  face.glyph[3] = (uint8_t)(minute / 10);
  face.glyph[4] = (uint8_t)(minute % 10);
  return face;
}

uint8_t clock_changed_cells(const ClockFace &a, const ClockFace &b) {
  uint8_t mask = 0;
  for (int i = 0; i < CLOCK_CELLS; i++) {
    if (a.glyph[i] != b.glyph[i]) mask |= (uint8_t)(1 << i);
  }
  return mask;
}

bool clock_cells_rows(const ClockLayout &layout, uint8_t mask, int *first_row, int *last_row) {
  bool any = false;
  for (int i = 0; i < CLOCK_CELLS; i++) {
    if (!(mask & (1 << i))) continue;
    const ClockRect &r = layout.cell[i];
    if (!any || r.y < *first_row) *first_row = r.y;
    if (!any || r.y + r.h - 1 > *last_row) *last_row = r.y + r.h - 1;
    any = true;
  }
  return any;
}

ClockLayout clock_layout(const ClockRect &area, int digit_w, int colon_w, int glyph_h) {
  ClockLayout layout;
  layout.area = area;
  const int total_w = 4 * digit_w + colon_w;
  int x = area.x + (area.w - total_w) / 2;
  const int y = area.y + (area.h - glyph_h) / 2;
  for (int i = 0; i < CLOCK_CELLS; i++) {
    const int w = (i == CLOCK_CELL_COLON) ? colon_w : digit_w;
    layout.cell[i] = ClockRect{x, y, w, glyph_h};
    x += w;
  }
  return layout;
}

ClockRect clock_area(ClockLayoutMode mode, int screen_w, int screen_h) {
  if (mode == CLOCK_LAYOUT_QUAD) return ClockRect{0, 0, screen_w / 2, screen_h / 2};
  return ClockRect{0, 0, screen_w, screen_h};
}

uint32_t clock_minute_start(uint32_t epoch) { return epoch - epoch % 60; }

uint32_t clock_display_minute(uint32_t now, uint32_t early_s) { return clock_minute_start(now + early_s); }

bool clock_online_due(uint32_t minute, uint32_t last_online, bool time_valid) {
  if (!time_valid || last_online == 0) return true;
  if (minute % CLOCK_ONLINE_INTERVAL_S == 0) return true;
  return minute >= last_online && minute - last_online >= CLOCK_ONLINE_INTERVAL_S;
}

uint32_t clock_next_minute(uint32_t now, uint32_t shown_minute) {
  uint32_t next = clock_minute_start(now) + 60;
  if (shown_minute + 60 > next) next = shown_minute + 60; // the minute on screen was drawn early
  return next;
}

uint64_t clock_next_sleep_us(uint64_t now_us, uint32_t shown_minute, uint32_t last_online, uint32_t lead_ms,
                             uint32_t online_lead_ms, uint32_t min_sleep_ms) {
  const uint32_t next = clock_next_minute((uint32_t)(now_us / 1000000ULL), shown_minute);
  const uint32_t lead = clock_online_due(next, last_online, true) ? online_lead_ms : lead_ms;
  const uint64_t wake_us = (uint64_t)next * 1000000ULL - (uint64_t)lead * 1000ULL;
  const uint64_t min_us = (uint64_t)min_sleep_ms * 1000ULL;
  if (wake_us <= now_us + min_us) return min_us;
  return wake_us - now_us;
}
