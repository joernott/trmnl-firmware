#ifdef CLOCK_MODE

#include <Arduino.h>
#include <battery.h>
#include <clock_logic.h>
#include <clock_mode.h>
#include <display.h>
#include <globals.h>
#include <power.h>
#include <sleep_session.h>
#include <sys/time.h>
#include <time.h>
#include <trmnl_log.h>

#include "clock_render.h"
#include "../displayed_image.h"

#ifdef BOARD_TRMNL_X
#include <touchbar_gesture.h>
#endif

// Wake this long before the minute: boot and drawing take about this long (measured, see lead_ms)
#define CLOCK_LEAD_DEFAULT_MS 2500
#define CLOCK_LEAD_MIN_MS     800
#define CLOCK_LEAD_MAX_MS     8000
// Online wakes start earlier, for Wi-Fi and the server
#define CLOCK_ONLINE_LEAD_MS 20000
// A wake this close to the next minute shows that minute already
#define CLOCK_EARLY_S 3
#define CLOCK_MIN_SLEEP_MS 500
// The full screen clock flashes once an hour against ghosting (the quadrant one with every new image)
#define CLOCK_FULL_REFRESH_S 3600

#define CLOCK_RTC_MAGIC 0xC10C0002

// What the battery corner shows (ClockRtcState::battery): a charge level of 0-100 % or one of these
#define CLOCK_BATTERY_HIDDEN  255
#define CLOCK_BATTERY_USB     254 // the charging icon
#define CLOCK_BATTERY_UNKNOWN 253 // the empty battery with a cross

// What is on the panel, kept through deep sleep
struct ClockRtcState {
  uint32_t magic;
  bool on_screen;        // `face` in `layout` is on the panel and nothing covers it
  uint8_t layout;        // ClockLayoutMode of the clock on the panel
  ClockFace face;        // the time on the panel
  uint32_t shown_minute; // epoch of the minute on the panel
  uint32_t last_online;  // the minute the last online wake was for
  uint32_t wake_target;  // the minute the sleep woke up for
  uint32_t lead_ms;      // how long from waking to the drawn minute
  uint8_t theme;         // ClockTheme of the digits on the panel
  uint8_t battery;       // what the battery corner shows (CLOCK_BATTERY_*)
};
RTC_DATA_ATTR static ClockRtcState rtc;

static bool loaded = false;
static ClockLayoutMode layout = CLOCK_LAYOUT_FULL; // from the preferences
static ClockTheme theme = CLOCK_THEME_DARK;        // from the preferences
static bool battery_on = false;                    // from the preferences
static String tz;
static uint32_t target_minute = 0; // the minute this wake is for
static bool online = false;        // this wake goes online
static bool toggled = false;       // the touch bar switched the layout this wake
static bool was_on_screen = false; // the clock was on the panel when the online wake started
static bool drawn_over_image = false;
static bool drew = false;          // the clock drew itself this wake
static bool touch_kept_panel = false; // the touch that woke the device was the clock's: nothing else drew

static void load(void) {
  if (loaded) return;
  loaded = true;
  if (rtc.magic != CLOCK_RTC_MAGIC) { // power on or reset: nothing known about the panel
    memset(&rtc, 0, sizeof(rtc));
    rtc.magic = CLOCK_RTC_MAGIC;
    rtc.lead_ms = CLOCK_LEAD_DEFAULT_MS;
    rtc.battery = CLOCK_BATTERY_HIDDEN;
  }
  layout = preferences.getUChar(PREFERENCES_CLOCK_LAYOUT, CLOCK_LAYOUT_FULL) == CLOCK_LAYOUT_QUAD ? CLOCK_LAYOUT_QUAD
                                                                                                   : CLOCK_LAYOUT_FULL;
  theme = preferences.getUChar(PREFERENCES_CLOCK_THEME, CLOCK_THEME_DARK) == CLOCK_THEME_LIGHT ? CLOCK_THEME_LIGHT
                                                                                              : CLOCK_THEME_DARK;
  battery_on = preferences.getBool(PREFERENCES_CLOCK_BATTERY, false);
  clock_render_set_style(theme, battery_on);
  tz = preferences.getString(PREFERENCES_CLOCK_TZ, "");
  if (tz.length() == 0) tz = CLOCK_DEFAULT_TZ;
  Log_info("Clock: layout %s, %s theme, battery icon %s, TZ %s", layout == CLOCK_LAYOUT_QUAD ? "quadrant" : "full screen",
           theme == CLOCK_THEME_LIGHT ? "light" : "dark", battery_on ? "on" : "off", tz.c_str());
}

// What the battery corner should show now (the fuel gauge was read early in the wake)
static uint8_t battery_state(void) {
  if (!battery_on) return CLOCK_BATTERY_HIDDEN;
  if (power().usbStatus() == UsbStatus::CONNECTED) return CLOCK_BATTERY_USB;
  const int soc = battery().readSoc();
  if (soc < 0) return CLOCK_BATTERY_UNKNOWN;
  return soc >= 97 ? 100 : (uint8_t)soc; // as display_draw_battery_icon draws it
}

static uint32_t now_epoch(void) { return (uint32_t)time(nullptr); }

static bool time_valid(void) { return now_epoch() >= CLOCK_VALID_EPOCH; }

// The minute to show now: the one this wake is for, or a later one when the wake ran long
static uint32_t current_minute(void) {
  const uint32_t m = clock_display_minute(now_epoch(), CLOCK_EARLY_S);
  return m > target_minute ? m : target_minute;
}

static ClockFace face_for(uint32_t minute) {
  // the NTP sync (configTime) sets TZ to UTC: set ours each time
  setenv("TZ", tz.c_str(), 1);
  tzset();
  time_t t = (time_t)minute;
  struct tm local;
  localtime_r(&t, &local);
  return clock_face(local.tm_hour, local.tm_min);
}

static void remember(uint32_t minute, const ClockFace &face) {
  rtc.on_screen = true;
  rtc.layout = layout;
  rtc.theme = theme;
  rtc.face = face;
  rtc.shown_minute = minute;
  drew = true;
}

// Brings the clock on the panel to the current minute, with as little drawing as it can
static void update_panel(bool panel_known) {
  const uint32_t minute = current_minute();
  const ClockFace face = face_for(minute);
  const uint8_t battery = battery_state();
  bool ok;
  bool repainted = true; // the battery corner too
  if (!panel_known || !rtc.on_screen || rtc.layout != layout) {
    Log_info("Clock: redrawing (%s)", layout == CLOCK_LAYOUT_QUAD ? "quadrant" : "full screen");
    ok = layout == CLOCK_LAYOUT_QUAD ? clock_render_area(layout, face) : clock_render_full(layout, face);
  } else if (rtc.theme != theme) {
    Log_info("Clock: switching to the %s theme", theme == CLOCK_THEME_LIGHT ? "light" : "dark");
    ok = clock_render_area(layout, face); // every pixel of the area, without a flash
  } else if (layout == CLOCK_LAYOUT_FULL && minute != rtc.shown_minute && minute % CLOCK_FULL_REFRESH_S == 0) {
    Log_info("Clock: hourly full refresh");
    ok = clock_render_full(layout, face);
  } else {
    ok = clock_render_partial(layout, rtc.face, face);
    repainted = false;
  }
  if (!ok) {
    rtc.on_screen = false; // draw it all again next time
    return;
  }
  remember(minute, face);
  if (repainted) {
    rtc.battery = battery;
  } else if (rtc.battery != battery) {
    Log_info("Clock: battery corner %u -> %u", rtc.battery, battery);
    if (clock_render_battery(layout, battery != CLOCK_BATTERY_HIDDEN)) {
      rtc.battery = battery;
    } else {
      rtc.on_screen = false;
    }
  }
}

// Waits for the minute this wake is for, less the time the update takes, when the wake came early
static void wait_for_minute(uint32_t update_ms) {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const int64_t now_ms = (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
  const int64_t wait_ms = (int64_t)target_minute * 1000 - update_ms - now_ms;
  if (wait_ms > 0 && wait_ms < 10000) delay((uint32_t)wait_ms);
}

// The usual time of a partial update; FastEPD's takes ~0.3 s on the TRMNL X
#define CLOCK_UPDATE_MS 400

// Learns how long a wake takes until it can draw, to wake that much before the minute next time
static void learn_lead(uint32_t ready_ms) {
  uint32_t took = ready_ms + CLOCK_UPDATE_MS + 300; // and a margin
  if (took < CLOCK_LEAD_MIN_MS) took = CLOCK_LEAD_MIN_MS;
  if (took > CLOCK_LEAD_MAX_MS) took = CLOCK_LEAD_MAX_MS;
  rtc.lead_ms = (rtc.lead_ms * 3 + took) / 4;
}

[[noreturn]] static void sleep_now(void) {
  display_sleep();
  goToSleep();
  abort(); // not reached
}

void clock_wake(const WakeContext &wake) {
  load();
  const uint32_t now = now_epoch();
  const bool valid = time_valid();
  // A timer wake comes a little before the minute it is for
  target_minute = clock_display_minute(now, CLOCK_EARLY_S);
  if (wake.reason == ESP_SLEEP_WAKEUP_TIMER && rtc.wake_target > now && rtc.wake_target - now <= 60) {
    target_minute = rtc.wake_target;
  }

  if (toggled) {
    // To full screen: draw it now. To the quadrant: fetch the image to draw it over.
    online = layout == CLOCK_LAYOUT_QUAD || !valid;
  } else if (wake.gpio) {
    online = layout == CLOCK_LAYOUT_QUAD || !valid; // touches in full screen only woke the clock
  } else if (wake.reason == ESP_SLEEP_WAKEUP_TIMER) {
    online = clock_online_due(target_minute, rtc.last_online, valid);
  } else {
    online = true; // power on, reset or update: sync the time and see what the server has
  }

  if (!online) {
    const uint32_t ready_ms = millis();
    wait_for_minute(CLOCK_UPDATE_MS);
    // A touch may have opened the menu over the clock: then draw it all again
    update_panel(!wake.gpio || touch_kept_panel);
    learn_lead(ready_ms);
    sleep_now();
  }

  Log_info("Clock: online wake for %lu", (unsigned long)target_minute);
  rtc.last_online = target_minute;
  // From here the upstream firmware may draw anything: the clock counts as gone until drawn again
  // (after a restart the panel shows the logo, whatever the RTC memory says)
  was_on_screen = rtc.on_screen && !toggled && (wake.reason == ESP_SLEEP_WAKEUP_TIMER || wake.gpio);
  rtc.on_screen = false;
}

void clock_before_time_sync(void) {
  preferences.remove("last_sync"); // Clock::setTimeFromNTP skips the sync for 24 h after the last one
}

bool clock_fetches_screen(void) {
  load();
  return layout == CLOCK_LAYOUT_QUAD;
}

void clock_finish_wake(void) {
  load();
  if (!time_valid()) {
    Log_info("Clock: no time yet - nothing to show");
    return;
  }
  if (drawn_over_image) {
    update_panel(true); // the minute may have changed since the image was drawn
  } else if (layout == CLOCK_LAYOUT_FULL && was_on_screen) {
    rtc.on_screen = true; // nothing else drew in a time sync: go on with partial updates
    update_panel(true);
  } else {
    update_panel(false);
  }
}

void clock_draw_over_image(void) {
  load();
  if (!time_valid()) return;
  const uint32_t minute = current_minute();
  const ClockFace face = face_for(minute);
  // in the frame buffer's own bit depth (full screen: all white): the image's refresh shows it
  clock_render_face(layout, face, 0x1f, true);
  remember(minute, face);
  rtc.battery = CLOCK_BATTERY_HIDDEN; // the white area covered it: clock_finish_wake draws it
  drawn_over_image = true;
}

bool clock_handle_touch(int intent, bool held) {
#ifdef BOARD_TRMNL_X
  load();
  const touchbar_intent_t i = (touchbar_intent_t)intent;
  if (i == touchbar_intent_t::MIDDLE && held) {
    layout = layout == CLOCK_LAYOUT_QUAD ? CLOCK_LAYOUT_FULL : CLOCK_LAYOUT_QUAD;
    preferences.putUChar(PREFERENCES_CLOCK_LAYOUT, layout);
    toggled = true;
    DisplayedImage::cover(); // the server's image must be drawn again, even when it did not change
    Log_info("Clock: switched to the %s layout", layout == CLOCK_LAYOUT_QUAD ? "quadrant" : "full screen");
    return true;
  }
  // Full screen has no images to page through: a left tap switches the theme, a right tap the battery icon
  if (layout == CLOCK_LAYOUT_FULL && (i == touchbar_intent_t::BACK || i == touchbar_intent_t::NEXT)) {
    if (i == touchbar_intent_t::BACK && !held) {
      theme = theme == CLOCK_THEME_LIGHT ? CLOCK_THEME_DARK : CLOCK_THEME_LIGHT;
      preferences.putUChar(PREFERENCES_CLOCK_THEME, theme);
      Log_info("Clock: switched to the %s theme", theme == CLOCK_THEME_LIGHT ? "light" : "dark");
    } else if (i == touchbar_intent_t::NEXT && !held) {
      battery_on = !battery_on;
      preferences.putBool(PREFERENCES_CLOCK_BATTERY, battery_on);
      Log_info("Clock: battery icon %s", battery_on ? "on" : "off");
    }
    clock_render_set_style(theme, battery_on);
    touch_kept_panel = true;
    return true;
  }
#endif
  return false;
}

uint64_t clock_sleep_us(void) {
  load();
  // A touch wake that ends without the clock drawing (e.g. the menu closed by itself, the tutorial
  // or the lock prompt) may have left something else on the panel
  const bool touch_wake = wakeup_reason == ESP_SLEEP_WAKEUP_EXT0 || wakeup_reason == ESP_SLEEP_WAKEUP_EXT1 ||
                          wakeup_reason == ESP_SLEEP_WAKEUP_GPIO;
  if (touch_wake && !drew) {
    Log_info("Clock: a touch wake drew over the clock - drawing it all again next time");
    rtc.on_screen = false;
    if (layout == CLOCK_LAYOUT_QUAD) {
      rtc.last_online = 0; // the whole screen needs the server's image again
      DisplayedImage::cover();
    }
  }
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  const uint64_t now_us = (uint64_t)tv.tv_sec * 1000000ULL + tv.tv_usec;
  const uint32_t shown = rtc.on_screen ? rtc.shown_minute : clock_minute_start((uint32_t)tv.tv_sec);
  const uint64_t us = clock_next_sleep_us(now_us, shown, rtc.last_online, rtc.lead_ms, CLOCK_ONLINE_LEAD_MS,
                                     CLOCK_MIN_SLEEP_MS);
  rtc.wake_target = clock_next_minute((uint32_t)tv.tv_sec, shown);
  Log_info("Clock: sleeping %lu ms for the minute %lu", (unsigned long)(us / 1000), (unsigned long)rtc.wake_target);
  return us;
}

#endif // CLOCK_MODE
