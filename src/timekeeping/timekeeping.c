#include "timekeeping/timekeeping.h"

#include <zephyr/kernel.h>

static struct k_spinlock lock;
static int64_t base_s; /* UTC epoch at uptime 0 */
static int16_t tz;
static bool is_set;

void timekeeping_set(uint32_t epoch_utc, int16_t tz_minutes)
{
	K_SPINLOCK(&lock) {
		base_s = (int64_t)epoch_utc - k_uptime_get() / MSEC_PER_SEC;
		tz = tz_minutes;
		is_set = true;
	}
}

bool timekeeping_is_set(void)
{
	return is_set;
}

uint32_t timekeeping_now(void)
{
	uint32_t now = 0;

	K_SPINLOCK(&lock) {
		if (is_set) {
			now = (uint32_t)(base_s + k_uptime_get() / MSEC_PER_SEC);
		}
	}
	return now;
}

bool timekeeping_local(uint32_t epoch_utc, struct tm *out)
{
	time_t local;
	bool ok;

	K_SPINLOCK(&lock) {
		local = (time_t)epoch_utc + tz * 60;
		ok = is_set;
	}
	return ok && gmtime_r(&local, out) != NULL;
}
