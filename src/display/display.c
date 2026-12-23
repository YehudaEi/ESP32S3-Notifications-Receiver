#include "display/display.h"

#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(app_display, LOG_LEVEL_INF);

#define MIN_BRIGHTNESS 5 /* below this the panel looks dead */

static const struct device *const panel = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));

#if DT_NODE_EXISTS(DT_ALIAS(pwm_lcd0))
static const struct pwm_dt_spec backlight = PWM_DT_SPEC_GET(DT_ALIAS(pwm_lcd0));
#define HAS_BACKLIGHT 1
#endif

static uint8_t brightness = 50;
static bool powered;

static void apply_backlight(void)
{
#ifdef HAS_BACKLIGHT
	uint32_t pulse = powered ? (uint32_t)((uint64_t)backlight.period * brightness / 100) : 0;
	int err = pwm_set_pulse_dt(&backlight, pulse);

	if (err) {
		LOG_ERR("Backlight failed (%d)", err);
	}
#endif
}

int display_init(void)
{
	if (!device_is_ready(panel)) {
		LOG_ERR("Panel not ready");
		return -ENODEV;
	}
#ifdef HAS_BACKLIGHT
	if (!pwm_is_ready_dt(&backlight)) {
		LOG_ERR("Backlight not ready");
		return -ENODEV;
	}
#endif
	return 0;
}

void display_set_power(bool on)
{
	int err;

	if (on == powered) {
		return;
	}
	powered = on;

	/* Panel first when turning on, last when turning off: no flash of old content */
	if (!on) {
		apply_backlight();
	}
	err = on ? display_blanking_off(panel) : display_blanking_on(panel);
	if (err && err != -ENOSYS && err != -ENOTSUP) {
		LOG_ERR("Blanking failed (%d)", err);
	}
	if (on) {
		apply_backlight();
	}
}

void display_set_backlight(uint8_t percent)
{
	brightness = CLAMP(percent, MIN_BRIGHTNESS, 100);
	apply_backlight();
}
