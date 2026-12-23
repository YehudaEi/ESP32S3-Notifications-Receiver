#include "battery/battery.h"

#include <errno.h>
#include <stdlib.h>
#include <zephyr/bluetooth/services/bas.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include "ui/ui_events.h"

LOG_MODULE_REGISTER(battery, LOG_LEVEL_INF);

#if DT_NODE_EXISTS(DT_NODELABEL(vbatt))

#define SAMPLE_PERIOD K_SECONDS(30)

static const struct device *const vbatt = DEVICE_DT_GET(DT_NODELABEL(vbatt));
static atomic_t percent = ATOMIC_INIT(-ENODATA);
static int filtered_mv;

static void sample(struct k_work *work)
{
	struct k_work_delayable *dwork = k_work_delayable_from_work(work);
	struct sensor_value v;

	k_work_schedule(dwork, SAMPLE_PERIOD);

	if (sensor_sample_fetch(vbatt) != 0 ||
	    sensor_channel_get(vbatt, SENSOR_CHAN_VOLTAGE, &v) != 0) {
		return;
	}

	int mv = v.val1 * 1000 + v.val2 / 1000;

	/* Radio and backlight load make the reading jump */
	filtered_mv = filtered_mv == 0 ? mv : (filtered_mv * 3 + mv) / 4;

	int pct = battery_mv_to_percent(filtered_mv);

	if (atomic_set(&percent, pct) != pct) {
		LOG_INF("Battery %d mV, %d%%", filtered_mv, pct);
#if defined(CONFIG_BT_BAS)
		bt_bas_set_battery_level(pct);
#endif
		ui_post(UI_EVT_BATTERY);
	}
}

static K_WORK_DELAYABLE_DEFINE(sample_work, sample);

void battery_init(void)
{
	if (!device_is_ready(vbatt)) {
		LOG_WRN("Battery measurement not available");
		return;
	}
	k_work_schedule(&sample_work, K_NO_WAIT);
}

int battery_percent(void)
{
	return atomic_get(&percent);
}

#else /* no battery divider on this board */

void battery_init(void)
{
}

int battery_percent(void)
{
	return -ENODEV;
}

#endif
