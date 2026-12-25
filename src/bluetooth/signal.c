#include "bluetooth/signal.h"

bool signal_update(struct signal *s, int8_t dbm)
{
	bool was = s->weak;

	if (dbm == SIGNAL_UNKNOWN) {
		return false;
	}
	/* The first one of a connection was seen 40 dB too low, so the average starts from
	 * the stronger of two
	 */
	if (s->readings < 2) {
		if (s->readings++ == 0 || dbm * 8 > s->average_x8) {
			s->average_x8 = dbm * 8;
		}
		if (s->readings < 2) {
			return false;
		}
	} else {
		/* A single reading jumps by 10 dB when a hand or a door is in the way */
		s->average_x8 = (s->average_x8 * 3 + dbm * 8) / 4;
	}

	if (s->average_x8 <= SIGNAL_WEAK_DBM * 8) {
		s->weak = true;
	} else if (s->average_x8 >= SIGNAL_GOOD_DBM * 8) {
		s->weak = false;
	}
	return s->weak != was;
}
