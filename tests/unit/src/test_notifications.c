#include <stdio.h>
#include <string.h>
#include <zephyr/ztest.h>

#include "notifications/notifications.h"

static struct notification out;

static struct notification make(uint32_t id, uint32_t time, const char *text)
{
	struct notification n = {.id = id, .time = time};

	strcpy(n.app, "App");
	strcpy(n.text, text);
	return n;
}

static enum notif_result put(uint32_t id, uint32_t time, const char *text)
{
	struct notification n = make(id, time, text);

	return notif_store_put(&n);
}

static void before(void *f)
{
	notif_store_clear();
	notif_store_sync_end();
}

ZTEST_SUITE(notifications, NULL, NULL, before, NULL, NULL);

ZTEST(notifications, test_newest_first_in_any_arrival_order)
{
	put(1, 100, "a");
	put(2, 300, "b");
	put(3, 200, "c");
	zassert_true(notif_store_get(0, &out));
	zassert_equal(out.id, 2);
	zassert_equal(notif_store_index_of(3), 1);
	zassert_equal(notif_store_index_of(1), 2);
	zassert_false(notif_store_get(3, &out));
	zassert_false(notif_store_get(-1, &out));
}

ZTEST(notifications, test_same_content_does_not_alert_or_turn_unread)
{
	zassert_equal(put(1, 100, "a"), NOTIF_ADDED);
	notif_store_mark_read(1);
	zassert_equal(put(1, 150, "a"), NOTIF_UNCHANGED);
	zassert_equal(notif_store_unread(), 0);
	zassert_equal(put(1, 150, "new text"), NOTIF_ADDED);
	zassert_equal(notif_store_unread(), 1);
	zassert_equal(notif_store_count(), 1);
}

ZTEST(notifications, test_full_store_evicts_the_oldest)
{
	for (int i = 0; i < NOTIF_MAX; i++) {
		put(100 + i, 1000 + i, "x");
	}
	zassert_equal(put(1, 5, "ancient"), NOTIF_UNCHANGED);
	zassert_equal(notif_store_index_of(1), -1);
	put(2, 5000, "new");
	zassert_equal(notif_store_count(), NOTIF_MAX);
	zassert_equal(notif_store_index_of(2), 0);
	zassert_equal(notif_store_index_of(100), -1, "the oldest is gone");
	/* An update of a stored one evicts nothing */
	put(101, 6000, "changed");
	zassert_equal(notif_store_count(), NOTIF_MAX);
}

ZTEST(notifications, test_full_store_keeps_a_delete_that_waits)
{
	uint32_t revision;

	for (int i = 0; i < NOTIF_MAX; i++) {
		put(100 + i, 1000 + i, "x");
	}
	notif_store_set_hidden(100, true);
	put(2, 5000, "new");
	zassert_equal(notif_store_index_of(101), -1, "the oldest that is not deleted is gone");
	zassert_true(notif_store_remove_hidden(100, &revision), "the phone would never hear of it");
}

ZTEST(notifications, test_sync_removes_what_the_phone_no_longer_has)
{
	put(1, 100, "a");
	put(2, 200, "b");
	notif_store_mark_read(1);
	notif_store_sync_begin();
	put(1, 100, "a");
	put(3, 300, "c");
	notif_store_sync_end();
	zassert_equal(notif_store_count(), 2);
	zassert_equal(notif_store_index_of(2), -1);
	zassert_equal(notif_store_unread(), 1, "1 stays read");
}

ZTEST(notifications, test_sync_end_alone_keeps_everything)
{
	put(1, 100, "a");
	notif_store_sync_begin();
	notif_store_sync_end();
	zassert_equal(notif_store_count(), 0);
	put(1, 100, "a");
	notif_store_sync_end();
	zassert_equal(notif_store_count(), 1);
}

ZTEST(notifications, test_hidden_is_out_of_sight_but_can_return)
{
	put(1, 100, "a");
	put(2, 200, "b");
	zassert_true(notif_store_set_hidden(2, true));
	zassert_equal(notif_store_count(), 1);
	zassert_equal(notif_store_unread(), 1);
	zassert_true(notif_store_get(0, &out));
	zassert_equal(out.id, 1);

	/* A sync that repeats it does not cancel the delete */
	put(2, 200, "b");
	zassert_equal(notif_store_count(), 1);

	notif_store_set_hidden(2, false);
	zassert_equal(notif_store_index_of(2), 0);
	zassert_false(notif_store_set_hidden(99, true));
}

/* The phone was away, and everything on it was replaced */
ZTEST(notifications, test_sync_into_a_full_store)
{
	for (int i = 0; i < NOTIF_MAX; i++) {
		put(100 + i, 1000 + i, "gone from the phone");
	}
	notif_store_sync_begin();
	for (int i = 0; i < NOTIF_MAX; i++) {
		put(200 + i, 500 - i, "older, and still there");
	}
	notif_store_sync_end();
	zassert_equal(notif_store_count(), NOTIF_MAX);
	zassert_equal(notif_store_index_of(200), 0);
}

ZTEST(notifications, test_new_content_cancels_the_delete)
{
	uint32_t revision;

	put(1, 100, "a");
	notif_store_set_hidden(1, true);
	put(1, 200, "not read yet");
	zassert_false(notif_store_remove_hidden(1, &revision));
	zassert_equal(notif_store_count(), 1);

	struct notification n = make(2, 300, "b");

	n.revision = 9;
	notif_store_put(&n);
	notif_store_set_hidden(2, true);
	zassert_true(notif_store_remove_hidden(2, &revision));
	zassert_equal(revision, 9);
	zassert_false(notif_store_set_hidden(2, false), "it is gone");
}
