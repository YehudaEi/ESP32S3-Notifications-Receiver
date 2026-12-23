#include "battery/battery.h"

#include <zephyr/sys/util.h>

int battery_mv_to_percent(int mv)
{
	static const struct {
		int mv;
		int pct;
	} curve[] = {
		{4150, 100}, {4050, 90}, {3970, 80}, {3900, 70}, {3840, 60}, {3790, 50},
		{3750, 40},  {3720, 30}, {3680, 20}, {3600, 10}, {3450, 3},  {3300, 0},
	};

	if (mv >= curve[0].mv) {
		return 100;
	}
	for (size_t i = 1; i < ARRAY_SIZE(curve); i++) {
		if (mv >= curve[i].mv) {
			int span = curve[i - 1].mv - curve[i].mv;

			return curve[i].pct +
			       (mv - curve[i].mv) * (curve[i - 1].pct - curve[i].pct) / span;
		}
	}
	return 0;
}
