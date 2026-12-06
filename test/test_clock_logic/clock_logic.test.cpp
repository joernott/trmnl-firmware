#include <clock_logic.h>
#include <unity.h>

// 2026-12-06 12:00:00 UTC, a quarter hour
static const uint32_t QUARTER = 1796558400UL;

void test_face_pads_and_splits() {
  ClockFace f = clock_face(9, 5);
  TEST_ASSERT_EQUAL_UINT8(0, f.glyph[0]);
  TEST_ASSERT_EQUAL_UINT8(9, f.glyph[1]);
  TEST_ASSERT_EQUAL_UINT8(CLOCK_GLYPH_COLON, f.glyph[2]);
  TEST_ASSERT_EQUAL_UINT8(0, f.glyph[3]);
  TEST_ASSERT_EQUAL_UINT8(5, f.glyph[4]);
}

void test_changed_cells_one_minute() {
  TEST_ASSERT_EQUAL_HEX8(1 << 4, clock_changed_cells(clock_face(12, 34), clock_face(12, 35)));
}

void test_changed_cells_hour_rollover() {
  TEST_ASSERT_EQUAL_HEX8((1 << 0) | (1 << 1) | (1 << 3) | (1 << 4),
                         clock_changed_cells(clock_face(19, 59), clock_face(20, 0)));
}

void test_changed_cells_same() { TEST_ASSERT_EQUAL_HEX8(0, clock_changed_cells(clock_face(7, 7), clock_face(7, 7))); }

void test_layout_centres_cells() {
  ClockLayout l = clock_layout(ClockRect{0, 0, 1000, 500}, 200, 100, 300);
  TEST_ASSERT_EQUAL_INT(50, l.cell[0].x);
  TEST_ASSERT_EQUAL_INT(100, l.cell[0].y);
  TEST_ASSERT_EQUAL_INT(450, l.cell[2].x);
  TEST_ASSERT_EQUAL_INT(100, l.cell[2].w);
  TEST_ASSERT_EQUAL_INT(550, l.cell[3].x);
  TEST_ASSERT_EQUAL_INT(750, l.cell[4].x);
  TEST_ASSERT_EQUAL_INT(950, l.cell[4].x + l.cell[4].w);
}

void test_cells_rows() {
  ClockLayout l = clock_layout(ClockRect{0, 0, 1000, 500}, 200, 100, 300);
  int first = -1, last = -1;
  TEST_ASSERT_TRUE(clock_cells_rows(l, 1 << 4, &first, &last));
  TEST_ASSERT_EQUAL_INT(100, first);
  TEST_ASSERT_EQUAL_INT(399, last);
  TEST_ASSERT_FALSE(clock_cells_rows(l, 0, &first, &last));
}

void test_quadrant_area() {
  ClockRect r = clock_area(CLOCK_LAYOUT_QUAD, 1872, 1404);
  TEST_ASSERT_EQUAL_INT(0, r.x);
  TEST_ASSERT_EQUAL_INT(0, r.y);
  TEST_ASSERT_EQUAL_INT(936, r.w);
  TEST_ASSERT_EQUAL_INT(702, r.h);
  r = clock_area(CLOCK_LAYOUT_FULL, 1872, 1404);
  TEST_ASSERT_EQUAL_INT(1872, r.w);
  TEST_ASSERT_EQUAL_INT(1404, r.h);
}

void test_display_minute_rounds_early_wakes_up() {
  TEST_ASSERT_EQUAL_UINT32(QUARTER + 60, clock_display_minute(QUARTER + 58, 3));
  TEST_ASSERT_EQUAL_UINT32(QUARTER, clock_display_minute(QUARTER + 56, 3));
}

void test_online_due_on_quarters() {
  TEST_ASSERT_TRUE(clock_online_due(QUARTER, QUARTER - 15 * 60, true));
  TEST_ASSERT_FALSE(clock_online_due(QUARTER + 60, QUARTER, true));
}

void test_online_due_without_time() {
  TEST_ASSERT_TRUE(clock_online_due(QUARTER + 60, QUARTER, false));
  TEST_ASSERT_TRUE(clock_online_due(QUARTER + 60, 0, true));
}

void test_online_due_after_missed_quarter() {
  // the last sync was at 11:59 (the 12:00 one came early): due again once 15 minutes have passed
  TEST_ASSERT_FALSE(clock_online_due(QUARTER + 60 * 3, QUARTER - 60, true));
  TEST_ASSERT_TRUE(clock_online_due(QUARTER + 60 * 14, QUARTER - 60, true));
}

void test_sleep_until_next_minute_with_lead() {
  // shown 12:01, now 12:01:00.5, lead 2 s: wake at 12:01:58
  uint64_t now_us = (uint64_t)(QUARTER + 60) * 1000000ULL + 500000ULL;
  TEST_ASSERT_EQUAL_UINT64(57500000ULL, clock_next_sleep_us(now_us, QUARTER + 60, QUARTER, 2000, 20000, 500));
}

void test_sleep_online_lead_before_quarter() {
  // shown 12:14, now 12:14:00: the next minute is a quarter, wake 20 s early
  uint64_t now_us = (uint64_t)(QUARTER + 14 * 60) * 1000000ULL;
  TEST_ASSERT_EQUAL_UINT64(40000000ULL, clock_next_sleep_us(now_us, QUARTER + 14 * 60, QUARTER, 2000, 20000, 500));
}

void test_sleep_after_early_draw() {
  // woke at 12:00:58 and already drew 12:01: sleep to just before 12:02
  uint64_t now_us = (uint64_t)(QUARTER + 58) * 1000000ULL;
  TEST_ASSERT_EQUAL_UINT64(60000000ULL, clock_next_sleep_us(now_us, QUARTER + 60, QUARTER, 2000, 20000, 500));
}

void test_sleep_never_below_minimum() {
  // woke too early to draw the next minute: a short nap, not a tight loop
  uint64_t now_us = (uint64_t)(QUARTER + 59) * 1000000ULL + 900000ULL;
  TEST_ASSERT_EQUAL_UINT64(500000ULL, clock_next_sleep_us(now_us, QUARTER, QUARTER, 2000, 20000, 500));
}

void setUp(void) {}
void tearDown(void) {}

int main(int argc, char **argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_face_pads_and_splits);
  RUN_TEST(test_changed_cells_one_minute);
  RUN_TEST(test_changed_cells_hour_rollover);
  RUN_TEST(test_changed_cells_same);
  RUN_TEST(test_layout_centres_cells);
  RUN_TEST(test_cells_rows);
  RUN_TEST(test_quadrant_area);
  RUN_TEST(test_display_minute_rounds_early_wakes_up);
  RUN_TEST(test_online_due_on_quarters);
  RUN_TEST(test_online_due_without_time);
  RUN_TEST(test_online_due_after_missed_quarter);
  RUN_TEST(test_sleep_until_next_minute_with_lead);
  RUN_TEST(test_sleep_online_lead_before_quarter);
  RUN_TEST(test_sleep_after_early_draw);
  RUN_TEST(test_sleep_never_below_minimum);
  return UNITY_END();
}
