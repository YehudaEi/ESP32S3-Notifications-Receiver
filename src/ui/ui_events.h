/* What other threads may tell the UI thread. Safe to post from any thread. */
#ifndef UI_EVENTS_H_
#define UI_EVENTS_H_

#include <zephyr/sys/util.h>

enum ui_event {
	UI_EVT_WAKE = BIT(0),      /* a touch */
	UI_EVT_ALERT = BIT(1),     /* a new notification that deserves attention */
	UI_EVT_NOTIFS = BIT(2),    /* the store changed */
	UI_EVT_LINK = BIT(3),      /* connection state */
	UI_EVT_PHONE = BIT(4),     /* phone status, media, replies, time */
	UI_EVT_CALL = BIT(5),
	UI_EVT_FIND_WATCH = BIT(6),
	UI_EVT_PAIRING = BIT(7),
	UI_EVT_PAIR_REJECTED = BIT(8),
	UI_EVT_BATTERY = BIT(9),
	UI_EVT_BUTTON = BIT(10),
	UI_EVT_MOTION = BIT(11),   /* lights the screen, but nobody has to be looking */
	UI_EVT_ANSWER_SENT = BIT(13), /* the reply or action reached the phone */
	UI_EVT_ANSWER_LOST = BIT(14),
	UI_EVT_ALERT_PRIORITY = BIT(12), /* with UI_EVT_ALERT: also in do not disturb */
};

void ui_post(uint32_t events);

#endif /* UI_EVENTS_H_ */
