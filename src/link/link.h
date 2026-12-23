/*
 * The phone link above the transport: turns received frames into state (the
 * notification store, phone status, media, call) and UI actions into events.
 */
#ifndef LINK_H_
#define LINK_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol/protocol.h"

#define LINK_MAX_REPLIES 6

struct phone_state {
	bool ready; /* encrypted, subscribed, HELLO sent */
	uint8_t battery;
	bool battery_known;
	bool charging;

	bool media_active;
	bool media_playing;
	char media_title[64];
	char media_artist[48];

	bool call_active;
	uint32_t call_id;
	char call_name[64];
	char call_app[32];

	bool find_watch;
	bool finding_phone;
	uint8_t language; /* enum language */

	uint8_t reply_count;
	char replies[LINK_MAX_REPLIES][32];
};

/* Transport side */
int link_receive(const uint8_t *frame, size_t len);
/* Reports what happened while out of range, then says hello. An error means that
 * the phone did not get all of it: call again to continue from where it stopped.
 */
int link_set_ready(bool ready);
void link_forget(void); /* the phone was unpaired: nothing of it may stay */

/* UI side */
void link_get_state(struct phone_state *out);
/* `revision` is what the user saw, so that the phone does not delete newer content */
/* The caller has already taken it out of the store */
void link_dismiss(uint32_t id, uint32_t revision);
/* The ones below report an error when the phone did not get it, and change nothing */
int link_dismiss_all(void);
int link_find_phone(bool on);
int link_media_key(enum media_key key);
int link_action(uint32_t id, uint8_t action);
int link_reply(uint32_t id, uint8_t action, uint8_t reply);
int link_call_action(enum call_action action);
void link_stop_find_watch(void);

/* Implemented by the transport (BLE, the simulator or a test) */
int transport_send(const uint8_t *data, size_t len);

#endif /* LINK_H_ */
