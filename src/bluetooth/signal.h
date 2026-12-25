/* Decides from RSSI readings when the phone is about to be out of range */
#ifndef BLUETOOTH_SIGNAL_H_
#define BLUETOOTH_SIGNAL_H_

#include <stdbool.h>
#include <stdint.h>

/* The link breaks at about -95 dBm. Two limits, so that it does not flicker. */
#define SIGNAL_WEAK_DBM -88
#define SIGNAL_GOOD_DBM -82
#define SIGNAL_UNKNOWN  127 /* the controller has no reading */

struct signal {
	int16_t average_x8; /* dBm * 8 */
	uint8_t readings;   /* up to 2 */
	bool weak;
};

/* Start with a zeroed struct on every connection. Returns whether `weak` changed. */
bool signal_update(struct signal *s, int8_t dbm);

#endif /* BLUETOOTH_SIGNAL_H_ */
