#include "watchdog/watchdog.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(app_watchdog, LOG_LEVEL_INF);

#if DT_NODE_HAS_STATUS_OKAY(DT_ALIAS(watchdog0)) && defined(CONFIG_WATCHDOG)

#define TIMEOUT_MS 10000

static const struct device *const wdt = DEVICE_DT_GET(DT_ALIAS(watchdog0));
static int channel = -1;

int watchdog_init(void)
{
	const struct wdt_timeout_cfg config = {
		.window = {.min = 0, .max = TIMEOUT_MS},
		.flags = WDT_FLAG_RESET_SOC,
	};
	int ret;

	if (!device_is_ready(wdt)) {
		return -ENODEV;
	}
	ret = wdt_install_timeout(wdt, &config);
	if (ret < 0) {
		return ret;
	}
	channel = ret;

	ret = wdt_setup(wdt, WDT_OPT_PAUSE_HALTED_BY_DBG);
	if (ret < 0) {
		channel = -1;
	}
	return ret;
}

void watchdog_feed(void)
{
	if (channel >= 0) {
		wdt_feed(wdt, channel);
	}
}

#else

int watchdog_init(void)
{
	return 0;
}

void watchdog_feed(void)
{
}

#endif
