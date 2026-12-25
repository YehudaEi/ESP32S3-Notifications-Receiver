/*
 * In-memory notification store, newest first. Thread safe: the BLE thread
 * writes, the UI thread reads copies.
 */
#ifndef NOTIFICATIONS_H_
#define NOTIFICATIONS_H_

#include <stdbool.h>
#include <stdint.h>

#define NOTIF_MAX         30
#define NOTIF_MAX_ACTIONS 3

enum notif_category {
	NOTIF_CAT_OTHER,
	NOTIF_CAT_MESSAGE,
	NOTIF_CAT_EMAIL,
	NOTIF_CAT_SOCIAL,
	NOTIF_CAT_CALENDAR,
	NOTIF_CAT_CALL,
	NOTIF_CAT_ALARM,
	NOTIF_CAT_COUNT,
};

struct notif_action {
	char title[24];
	bool is_reply;
};

struct notification {
	uint32_t id;
	uint32_t time; /* UTC epoch, seconds */
	uint32_t revision; /* changes with the content, also when that is hidden or cut */
	uint32_t icon; /* of the app, for icons_get(). 0: the phone sent none */
	uint8_t category;
	uint8_t action_count;
	bool priority;
	bool silent;
	bool read;
	bool hidden; /* deletion pending, can still be undone */
	bool synced; /* seen during the sync in progress */
	char app[32];
	char title[192];
	char text[384];
	struct notif_action actions[NOTIF_MAX_ACTIONS];
};

enum notif_result {
	NOTIF_ADDED,     /* new or changed: worth an alert */
	NOTIF_UNCHANGED, /* the same content was already stored */
};

enum notif_result notif_store_put(const struct notification *n);
bool notif_store_remove(uint32_t id);
void notif_store_clear(void);

/* Everything not received between begin and end is gone from the phone */
void notif_store_sync_begin(void);
void notif_store_sync_end(void);

/* Only visible (not hidden) entries are counted and indexed */
int notif_store_count(void);
int notif_store_unread(void);
bool notif_store_get(int index, struct notification *out);
int notif_store_index_of(uint32_t id);

void notif_store_mark_read(uint32_t id);
bool notif_store_set_hidden(uint32_t id, bool hidden);

/* Removes it only if it is still hidden: new content made it visible again.
 * Returns whether it did, and the revision that was removed.
 */
bool notif_store_remove_hidden(uint32_t id, uint32_t *revision);

#endif /* NOTIFICATIONS_H_ */
