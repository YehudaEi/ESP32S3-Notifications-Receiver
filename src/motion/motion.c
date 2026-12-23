#include "motion/motion.h"

#include <stdlib.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "settings/app_settings.h"
#include "ui/ui_events.h"

LOG_MODULE_REGISTER(motion, LOG_LEVEL_INF);

#if DT_HAS_COMPAT_STATUS_OKAY(qst_qmi8658a)

#define SAMPLE_PERIOD K_MSEC(150)
#define THRESHOLD     2500 /* mm/s^2 between two samples, summed over the axes */
#define HOLDOFF_MS    3000

static const struct device *const imu = DEVICE_DT_GET_ONE(qst_qmi8658a);

static void sample(struct k_work *work)
{
	static int64_t last[3];
	static bool primed;
	static int64_t last_wake;
	struct sensor_value v[3];
	int64_t delta = 0;

	k_work_schedule(k_work_delayable_from_work(work), SAMPLE_PERIOD);

	if (!app_settings.wake_on_motion) {
		primed = false;
		return;
	}
	if (sensor_sample_fetch(imu) != 0 ||
	    sensor_channel_get(imu, SENSOR_CHAN_ACCEL_XYZ, v) != 0) {
		return;
	}

	for (int i = 0; i < 3; i++) {
		int64_t now = sensor_value_to_milli(&v[i]);

		delta += llabs(now - last[i]);
		last[i] = now;
	}

	if (primed && delta > THRESHOLD && k_uptime_get() - last_wake > HOLDOFF_MS) {
		last_wake = k_uptime_get();
		ui_post(UI_EVT_MOTION);
	}
	primed = true;
}

static K_WORK_DELAYABLE_DEFINE(sample_work, sample);

void motion_init(void)
{
	if (!device_is_ready(imu)) {
		LOG_WRN("IMU not found, wake on motion is off");
		return;
	}
	k_work_schedule(&sample_work, SAMPLE_PERIOD);
}

#else

void motion_init(void)
{
}

#endif
