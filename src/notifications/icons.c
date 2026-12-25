#include "notifications/icons.h"

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define ICONS_MAX 12

static K_MUTEX_DEFINE(lock); /* guards everything below */
static struct {
	uint32_t id;
	uint32_t used; /* the higher, the later */
	uint8_t pixels[ICON_BYTES];
} icons[ICONS_MAX];
static uint32_t uses;

void icons_put(uint32_t id, const uint8_t *pixels)
{
	int slot = 0;

	if (id == 0) {
		return;
	}
	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < ICONS_MAX; i++) {
		if (icons[i].id == id) {
			slot = i;
			break;
		}
		if (icons[i].used < icons[slot].used) {
			slot = i;
		}
	}
	icons[slot].id = id;
	icons[slot].used = ++uses;
	memcpy(icons[slot].pixels, pixels, ICON_BYTES);
	k_mutex_unlock(&lock);
}

bool icons_get(uint32_t id, uint8_t *pixels)
{
	bool found = false;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; id != 0 && i < ICONS_MAX && !found; i++) {
		if (icons[i].id == id) {
			icons[i].used = ++uses;
			memcpy(pixels, icons[i].pixels, ICON_BYTES);
			found = true;
		}
	}
	k_mutex_unlock(&lock);
	return found;
}

void icons_clear(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	memset(icons, 0, sizeof(icons));
	k_mutex_unlock(&lock);
}
