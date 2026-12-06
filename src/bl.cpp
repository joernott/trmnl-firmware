#include <Arduino.h>
#include <ArduinoLog.h>
#include <app_logger.h>
#include <bl.h>
#include <display.h>
#include <display_session.h>
#include <globals.h>
#include <request_handling.h>
#include <setup_session.h>
#include <sleep_session.h>
#include <status_screens.h>
#include <trmnl_log.h>
#include <wake_init.h>
#include <wifi_session.h>

#ifdef CLOCK_MODE
#include <clock_mode.h>
#endif

#ifdef BOARD_TRMNL_X
#include <WifiCaptive.h>
#include <panel_power_check.h>
#include <touchbar_actions.h>
#endif

// Fetches the screen from /api/display, shows it (or the error), then handles what the response asks for
static void showScreen(bool should_show_error_now) {
  https_request_err_e request_result = downloadAndShow(battery_voltage);
  Log.info("%s [%d]: request result - %s\r\n", __FILE__, __LINE__, https_request_err_str(request_result));
  showImageTooBigIfNeeded(request_result);
  applyRetryPolicy(request_result, should_show_error_now); // may sleep
  submitStoredLogs();
  showFriendlyIdIfUnregistered(request_result);
  resetIfRequested(request_result);
#if !defined(CLOCK_MODE) || defined(CLOCK_ALLOW_SERVER_OTA)
  updateFirmwareIfDue(); // a server pushing the official firmware would replace the clock
#endif
  showRequestResult(request_result);
}

/**
 * @brief Function to init business logic module
 * @param none
 * @return none
 */
void bl_init(void) {
  uint32_t init_time = bootEarly();
  wifiSessionInit();
  initPeripherals();
  WakeContext wake = readWakeContext();
  openPreferences();
  startBoardHardware(wake, init_time);
#ifdef CLOCK_MODE
  clock_wake(wake); // wakes without network end here
  if (wake.reason != ESP_SLEEP_WAKEUP_TIMER && !wake.gpio) showWakeLogo();
#else
  if (wake.reason != ESP_SLEEP_WAKEUP_TIMER) showWakeLogo();
#endif
  logVersions();
#ifdef BOARD_TRMNL_X
  // Warehouse and returns: power on or reset the X near this network (by default the OG QA's
  // network). Not after a software restart, such as the one after every update.
  if (esp_reset_reason() == ESP_RST_POWERON && findNetwork(QA_NETWORK_SSID)) {
    checkPanelPower();
    display_sleep();
    goToSleep();
  }
#endif

  wifiSessionConnect(wake.showErrorsNow);
#ifdef CLOCK_MODE
  clock_before_time_sync();
#endif
  updateTimeSinceSleep();
  ensureDeviceSetUp(); // may sleep
  submitStoredLogs();
  log_retry = true;

  // OTA checking, image checking and drawing
#ifdef CLOCK_MODE
  if (clock_fetches_screen()) showScreen(wake.showErrorsNow);
#else
  showScreen(wake.showErrorsNow);
#endif
#ifdef BOARD_TRMNL_X
  touchbar_stay_awake([] { showScreen(true); });
#endif
#ifdef CLOCK_MODE
  clock_finish_wake();
#endif

  // display go to sleep
  Log_info("%s [%d]: BL done, going to sleep...", __FILE__, __LINE__);
  display_sleep();
  goToSleep();
} /* bl_init() */

/**
 * @brief Function to process business logic module
 * @param none
 * @return none
 */
void bl_process(void) {}
