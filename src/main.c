/*
 * YNotificator: a round BLE screen that shows the phone's notifications.
 *
 * main() is the UI thread: it owns LVGL and feeds the watchdog. Every other
 * thread talks to it through ui_post().
 */
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>

#include <zephyr/app_version.h>

#include "battery/battery.h"
#include "bluetooth/bluetooth.h"
#include "display/display.h"
#include "motion/motion.h"
#include "settings/app_settings.h"
#include "sim/sim.h"
#include "ui/ui.h"
#include "watchdog/watchdog.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

int main(void)
{
	LOG_INF("YNotificator %s", APP_VERSION_STRING);

	if (watchdog_init() != 0) {
		LOG_ERR("Watchdog unavailable, continuing without it");
	}

	if (display_init() != 0) {
		/* Nothing useful can be done without a screen */
		LOG_ERR("Display failed, restarting");
		k_sleep(K_SECONDS(5));
		sys_reboot(SYS_REBOOT_COLD);
	}

	app_settings_init();
	ui_init();
	battery_init();
	motion_init();

	/* The screen stays usable without Bluetooth, and shows that it is off */
	if (bluetooth_init() != 0) {
		LOG_ERR("Bluetooth unavailable");
	}

	sim_init();
	ui_run();
	return 0;
}
