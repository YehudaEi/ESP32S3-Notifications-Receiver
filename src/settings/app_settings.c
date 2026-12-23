#include "settings/app_settings.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/util.h>

LOG_MODULE_REGISTER(app_settings, LOG_LEVEL_INF);

struct app_settings app_settings = {
	.brightness = 60,
	.screen_timeout = 15,
	.dnd = false,
	.wake_on_motion = true,
};

static struct app_settings saved;

/* One key per value: a field can be added without invalidating the others */
static const struct {
	const char *name;
	void *live;
	void *saved;
	size_t size;
} items[] = {
	{"brightness", &app_settings.brightness, &saved.brightness, sizeof(saved.brightness)},
	{"timeout", &app_settings.screen_timeout, &saved.screen_timeout,
	 sizeof(saved.screen_timeout)},
	{"dnd", &app_settings.dnd, &saved.dnd, sizeof(saved.dnd)},
	{"motion", &app_settings.wake_on_motion, &saved.wake_on_motion,
	 sizeof(saved.wake_on_motion)},
	{"hebrew", &app_settings.hebrew, &saved.hebrew, sizeof(saved.hebrew)},
};

static int on_load(const char *key, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	for (size_t i = 0; i < ARRAY_SIZE(items); i++) {
		if (settings_name_steq(key, items[i].name, NULL)) {
			if (len != items[i].size) {
				return -EINVAL;
			}
			ssize_t n = read_cb(cb_arg, items[i].live, len);

			return n < 0 ? (int)n : 0;
		}
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(app, "app", NULL, on_load, NULL, NULL);

int app_settings_init(void)
{
	int err = settings_subsys_init();

	if (err == 0) {
		err = settings_load_subtree("app");
	}
	if (err) {
		LOG_ERR("Settings unavailable, using defaults (%d)", err);
	}
	saved = app_settings;
	return err;
}

void app_settings_save(void)
{
	for (size_t i = 0; i < ARRAY_SIZE(items); i++) {
		char name[24];

		if (memcmp(items[i].live, items[i].saved, items[i].size) == 0) {
			continue;
		}
		snprintk(name, sizeof(name), "app/%s", items[i].name);

		int err = settings_save_one(name, items[i].live, items[i].size);

		if (err) {
			LOG_ERR("Saving %s failed (%d)", name, err);
			continue;
		}
		memcpy(items[i].saved, items[i].live, items[i].size);
	}
}
