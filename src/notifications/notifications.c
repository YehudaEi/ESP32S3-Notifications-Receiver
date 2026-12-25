#include "notifications/notifications.h"

#include <string.h>
#include <zephyr/kernel.h>

static struct notification store[NOTIF_MAX];
static int count;
static bool syncing;
static K_MUTEX_DEFINE(lock);

static int find(uint32_t id)
{
	for (int i = 0; i < count; i++) {
		if (store[i].id == id) {
			return i;
		}
	}
	return -1;
}

static void remove_at(int i)
{
	memmove(&store[i], &store[i + 1], (count - i - 1) * sizeof(store[0]));
	count--;
}

static bool same_content(const struct notification *a, const struct notification *b)
{
	return a->revision == b->revision && strcmp(a->app, b->app) == 0 && strcmp(a->title, b->title) == 0 &&
	       strcmp(a->text, b->text) == 0;
}

enum notif_result notif_store_put(const struct notification *n)
{
	enum notif_result result = NOTIF_ADDED;
	struct notification state = {0};
	int i;

	k_mutex_lock(&lock, K_FOREVER);

	i = find(n->id);
	if (i >= 0) {
		if (same_content(&store[i], n)) {
			state.read = store[i].read;
			state.hidden = store[i].hidden;
			result = NOTIF_UNCHANGED;
		}
		remove_at(i);
	} else if (count == NOTIF_MAX) {
		int victim = count - 1;

		/* One that waits for its undo has not been reported to the phone yet */
		while (victim > 0 && store[victim].hidden) {
			victim--;
		}

		/* During a sync, what the phone has not repeated so far is likely gone */
		for (int j = count - 1; syncing && j >= 0; j--) {
			if (!store[j].synced && !store[j].hidden) {
				victim = j;
				break;
			}
		}
		if (n->time < store[victim].time && !(syncing && !store[victim].synced)) {
			/* Older than everything stored: nothing to evict for it */
			k_mutex_unlock(&lock);
			return NOTIF_UNCHANGED;
		}
		remove_at(victim);
	}

	/* A sync may arrive in any order, so the position comes from the time */
	for (i = 0; i < count && store[i].time > n->time; i++) {
	}
	memmove(&store[i + 1], &store[i], (count - i) * sizeof(store[0]));
	store[i] = *n;
	store[i].read = state.read;
	store[i].hidden = state.hidden;
	store[i].synced = true;
	count++;

	k_mutex_unlock(&lock);
	return result;
}

bool notif_store_remove(uint32_t id)
{
	k_mutex_lock(&lock, K_FOREVER);
	int i = find(id);

	if (i >= 0) {
		remove_at(i);
	}
	k_mutex_unlock(&lock);
	return i >= 0;
}

void notif_store_clear(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	count = 0;
	k_mutex_unlock(&lock);
}

void notif_store_sync_begin(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	syncing = true;
	for (int i = 0; i < count; i++) {
		store[i].synced = false;
	}
	k_mutex_unlock(&lock);
}

void notif_store_sync_end(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	/* An END without its BEGIN must not wipe the list */
	if (syncing) {
		for (int i = count - 1; i >= 0; i--) {
			if (!store[i].synced) {
				remove_at(i);
			}
		}
	}
	syncing = false;
	k_mutex_unlock(&lock);
}

int notif_store_count(void)
{
	int n = 0;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < count; i++) {
		n += !store[i].hidden;
	}
	k_mutex_unlock(&lock);
	return n;
}

int notif_store_unread(void)
{
	int n = 0;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < count; i++) {
		n += !store[i].hidden && !store[i].read;
	}
	k_mutex_unlock(&lock);
	return n;
}

bool notif_store_get(int index, struct notification *out)
{
	bool found = false;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < count && index >= 0; i++) {
		if (!store[i].hidden && index-- == 0) {
			*out = store[i];
			found = true;
		}
	}
	k_mutex_unlock(&lock);
	return found;
}

int notif_store_index_of(uint32_t id)
{
	int visible = 0;
	int result = -1;

	k_mutex_lock(&lock, K_FOREVER);
	for (int i = 0; i < count; i++) {
		if (store[i].hidden) {
			continue;
		}
		if (store[i].id == id) {
			result = visible;
			break;
		}
		visible++;
	}
	k_mutex_unlock(&lock);
	return result;
}

void notif_store_mark_read(uint32_t id)
{
	k_mutex_lock(&lock, K_FOREVER);
	int i = find(id);

	if (i >= 0) {
		store[i].read = true;
	}
	k_mutex_unlock(&lock);
}

bool notif_store_set_hidden(uint32_t id, bool hidden)
{
	k_mutex_lock(&lock, K_FOREVER);
	int i = find(id);

	if (i >= 0) {
		store[i].hidden = hidden;
	}
	k_mutex_unlock(&lock);
	return i >= 0;
}

bool notif_store_remove_hidden(uint32_t id, uint32_t *revision)
{
	k_mutex_lock(&lock, K_FOREVER);
	int i = find(id);
	bool hidden = i >= 0 && store[i].hidden;

	if (hidden) {
		*revision = store[i].revision;
		remove_at(i);
	}
	k_mutex_unlock(&lock);
	return hidden;
}
