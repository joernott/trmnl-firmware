#ifdef CLOCK_MODE

#include "clock_render.h"

#include <PNGdec.h>
#include <epd_driver.h>
#include <string.h>
#include <trmnl_log.h>

#include <new>

#include "clock_digits_data.h"

#ifndef PARALLEL_EPD
#error "CLOCK_MODE draws with FastEPD's partial updates (TRMNL X)"
#endif

static const ClockDigitSet &digit_set(ClockLayoutMode mode) {
  return mode == CLOCK_LAYOUT_QUAD ? clock_digits_quad : clock_digits_full;
}

ClockLayout clock_render_layout(ClockLayoutMode mode) {
  const ClockDigitSet &set = digit_set(mode);
  return clock_layout(clock_area(mode, bbep.width(), bbep.height()), set.digit_w, set.colon_w, set.h);
}

// White in the frame buffer's bit depth (black is 0 in all of them)
static uint8_t white(void) {
  switch (bbep.getMode()) {
  case BB_MODE_2BPP:
    return 3;
  case BB_MODE_4BPP:
    return 15;
  default:
    return BBEP_WHITE;
  }
}

struct GlyphTarget {
  int x, y;
};

// Sets the black pixels of one decoded line; the cell is white already
static int draw_glyph_line(PNGDRAW *pDraw) {
  const GlyphTarget *t = (const GlyphTarget *)pDraw->pUser;
  if (pDraw->iBpp != 1) return 0; // clock_digits.py embeds 1-bit PNGs only
  uint8_t invert = 0;
  if (pDraw->iPixelType == PNG_PIXEL_INDEXED) {
    // which palette entry is the brighter one: that one is white
    const uint32_t gray0 = pDraw->pPalette[0] + (pDraw->pPalette[1] << 2) + pDraw->pPalette[2];
    const uint32_t gray1 = pDraw->pPalette[3] + (pDraw->pPalette[4] << 2) + pDraw->pPalette[5];
    if (gray0 > gray1) invert = 0xff;
  }
  const uint8_t *s = pDraw->pPixels;
  const int y = t->y + pDraw->y;
  for (int x = 0; x < pDraw->iWidth; x += 8) {
    const uint8_t bits = s[x >> 3] ^ invert; // 1 = white
    if (bits == 0xff) continue;
    for (int b = 0; b < 8 && x + b < pDraw->iWidth; b++) {
      if (!(bits & (0x80 >> b))) bbep.drawPixel(t->x + x + b, y, BBEP_BLACK);
    }
  }
  return 1;
}

static PNG *png_decoder(void) {
  static PNG *png = nullptr;
  if (!png) png = new (std::nothrow) PNG(); // ~49 KB, kept for the whole wake
  return png;
}

static void draw_glyph(const ClockDigitSet &set, uint8_t glyph, const ClockRect &cell) {
  PNG *png = png_decoder();
  if (!png || glyph > CLOCK_GLYPH_COLON) return;
  GlyphTarget target = {cell.x, cell.y};
  int rc = png->openRAM((uint8_t *)set.png[glyph], (int)set.len[glyph], draw_glyph_line);
  if (rc == PNG_SUCCESS) {
    rc = png->decode(&target, 0);
    png->close();
  }
  if (rc != PNG_SUCCESS) Log_error("Clock: glyph %d not drawn (PNG error %d)", glyph, rc);
}

void clock_render_face(ClockLayoutMode mode, const ClockFace &face, uint8_t mask, bool fill_area) {
  const ClockDigitSet &set = digit_set(mode);
  const ClockLayout layout = clock_render_layout(mode);
  const uint8_t w = white();
  if (fill_area) bbep.fillRect(layout.area.x, layout.area.y, layout.area.w, layout.area.h, w);
  for (int i = 0; i < CLOCK_CELLS; i++) {
    if (!(mask & (1 << i))) continue;
    const ClockRect &c = layout.cell[i];
    if (!fill_area) bbep.fillRect(c.x, c.y, c.w, c.h, w);
    draw_glyph(set, face.glyph[i], c);
  }
}

// A white 1-bit frame, with the previous frame the same: a partial update then drives only what is
// drawn differently into the two
static void start_1bit_frames(void) {
  bbep.setMode(BB_MODE_1BPP);
  bbep.fillScreen(BBEP_WHITE);
  bbep.setPreviousMode(BB_MODE_1BPP);
  memcpy(bbep.previousBuffer(), bbep.currentBuffer(), bbep.width() * bbep.height() / 8);
}

static void copy_to_previous(void) {
  memcpy(bbep.previousBuffer(), bbep.currentBuffer(), bbep.width() * bbep.height() / 8);
}

static bool partial_rows(int first, int last) {
  const int rc = bbep.partialUpdate(false, first, last);
  if (rc != BBEP_SUCCESS) Log_error("Clock: partial update failed (%d)", rc);
  return rc == BBEP_SUCCESS;
}

bool clock_render_partial(ClockLayoutMode mode, const ClockFace &old_face, const ClockFace &face) {
  const uint8_t mask = clock_changed_cells(old_face, face);
  int first = 0, last = 0;
  if (!clock_cells_rows(clock_render_layout(mode), mask, &first, &last)) return true; // nothing changed
  start_1bit_frames();
  clock_render_face(mode, old_face, mask, false);
  copy_to_previous();
  clock_render_face(mode, face, mask, false);
  return partial_rows(first, last);
}

bool clock_render_area(ClockLayoutMode mode, const ClockFace &face) {
  const ClockLayout layout = clock_render_layout(mode);
  const ClockRect &a = layout.area;
  start_1bit_frames();
  clock_render_face(mode, face, 0x1f, true);
  copy_to_previous();
  // The previous frame the inverse of the new one in the area: the update drives every pixel there
  const int pitch = bbep.width() / 8;
  uint8_t *prev = bbep.previousBuffer();
  const int x0 = a.x / 8, x1 = (a.x + a.w + 7) / 8;
  for (int y = a.y; y < a.y + a.h; y++) {
    uint8_t *row = prev + y * pitch;
    for (int x = x0; x < x1 && x < pitch; x++)
      row[x] ^= 0xff;
  }
  return partial_rows(a.y, a.y + a.h - 1);
}

bool clock_render_full(ClockLayoutMode mode, const ClockFace &face) {
  bbep.setMode(BB_MODE_1BPP);
  bbep.fillScreen(BBEP_WHITE);
  clock_render_face(mode, face, 0x1f, true);
  int rc = bbep.einkPower(1);
  if (rc == BBEP_SUCCESS) rc = bbep.fullUpdate(CLEAR_FAST, false);
  if (rc != BBEP_SUCCESS) Log_error("Clock: full update failed (%d)", rc);
  return rc == BBEP_SUCCESS;
}

#endif // CLOCK_MODE
