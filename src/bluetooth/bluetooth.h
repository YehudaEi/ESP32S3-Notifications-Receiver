#ifndef BLUETOOTH_H_
#define BLUETOOTH_H_

#include <stdbool.h>
#include <stdint.h>

enum bt_state {
	BT_STATE_OFF,          /* no controller (simulator) or init failed */
	BT_STATE_ADVERTISING,
	BT_STATE_CONNECTED,    /* link up, not encrypted or not subscribed yet */
	BT_STATE_READY,
};

int bluetooth_init(void);
enum bt_state bluetooth_state(void);
bool bluetooth_is_paired(void);

bool bluetooth_signal_weak(void); /* connected, and close to the end of the range */

/* Six digit code to show while pairing, or -1 */
int bluetooth_passkey(void);

/* Drops the bond, so a different phone can pair. Runs in the background. */
void bluetooth_forget_phone(void);

#endif /* BLUETOOTH_H_ */
