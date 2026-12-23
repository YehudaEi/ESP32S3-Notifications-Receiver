#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

#include "link/link.h"
#include "notifications/notifications.h"
#include "stubs.h"
#include "timekeeping/timekeeping.h"
#include "ui/ui_events.h"

static struct msg m;
static struct notification n;
static struct phone_state st;

static void before(void *f)
{
	link_set_ready(false);
	link_set_ready(true); /* flushes dismissals of an earlier test */
	notif_store_clear();
	stubs_reset();
}

ZTEST_SUITE(link, NULL, NULL, before, NULL, NULL);

static void build_notify(uint32_t id, uint8_t flags, const char *text)
{
	const uint8_t reply[] = {ACTION_FLAG_REPLY, 'R'};

	msg_begin(&m, CMD_NOTIFY);
	msg_u32(&m, TAG_ID, id);
	msg_u32(&m, TAG_TIME, 1000);
	msg_u8(&m, TAG_CATEGORY, NOTIF_CAT_MESSAGE);
	msg_u8(&m, TAG_FLAGS, flags);
	msg_str(&m, TAG_APP, "WhatsApp");
	msg_str(&m, TAG_TITLE, "אמא");
	msg_str(&m, TAG_TEXT, text);
	msg_add(&m, TAG_ACTION, reply, sizeof(reply));
}

ZTEST(link, test_notification_in_small_and_large_frames)
{
	const size_t sizes[] = {2, 20, 244};

	for (size_t i = 0; i < ARRAY_SIZE(sizes); i++) {
		notif_store_clear();
		stubs_reset();
		build_notify(7, 0, "שלום");
		zassert_ok(msg_send(&m, sizes[i]));
		zassert_true(notif_store_get(0, &n));
		zassert_equal(n.id, 7);
		zassert_str_equal(n.app, "WhatsApp");
		zassert_str_equal(n.title, "אמא");
		zassert_str_equal(n.text, "שלום");
		zassert_equal(n.category, NOTIF_CAT_MESSAGE);
		zassert_equal(n.action_count, 1);
		zassert_true(n.actions[0].is_reply);
		zassert_true(posted & UI_EVT_ALERT);
	}
}

ZTEST(link, test_silent_and_repeated_do_not_alert)
{
	build_notify(7, NOTIFY_FLAG_SILENT, "a");
	msg_send(&m, 20);
	zassert_false(posted & UI_EVT_ALERT);
	build_notify(8, 0, "b");
	msg_send(&m, 20);
	posted = 0;
	msg_send(&m, 20);
	zassert_false(posted & UI_EVT_ALERT);
}

ZTEST(link, test_malformed_notifications_are_not_stored)
{
	msg_begin(&m, CMD_NOTIFY);
	msg_str(&m, TAG_TEXT, "no id");
	zassert_equal(msg_send(&m, 20), -EINVAL);

	build_notify(7, 0, "cut");
	m.len -= 1;
	zassert_equal(msg_send(&m, 20), -EBADMSG);
	zassert_equal(notif_store_count(), 0);

	msg_begin(&m, 0x7f);
	zassert_equal(msg_send(&m, 20), -ENOTSUP);
}

ZTEST(link, test_unknown_tag_and_category_are_tolerated)
{
	build_notify(7, 0, "a");
	msg_u32(&m, 200, 5);
	msg_u8(&m, TAG_CATEGORY, 99);
	zassert_ok(msg_send(&m, 20));
	zassert_true(notif_store_get(0, &n));
	zassert_equal(n.category, NOTIF_CAT_OTHER);
}

ZTEST(link, test_limits_on_actions_and_replies)
{
	const uint8_t a[] = {0, 'x'};

	build_notify(7, 0, "a");
	for (int i = 0; i < 10; i++) {
		msg_add(&m, TAG_ACTION, a, sizeof(a));
	}
	zassert_ok(msg_send(&m, 20));
	notif_store_get(0, &n);
	zassert_equal(n.action_count, NOTIF_MAX_ACTIONS);

	msg_begin(&m, CMD_REPLIES);
	for (int i = 0; i < 10; i++) {
		msg_str(&m, TAG_REPLY, "a reply that is much longer than the room for one");
	}
	zassert_ok(msg_send(&m, 100));
	link_get_state(&st);
	zassert_equal(st.reply_count, LINK_MAX_REPLIES);
	zassert_equal(strlen(st.replies[0]), sizeof(st.replies[0]) - 1);
}

ZTEST(link, test_hello_follows_offline_dismissals)
{
	link_set_ready(false);
	stubs_reset();
	build_notify(5, 0, "a");
	msg_send(&m, 20);
	link_dismiss(5);
	link_dismiss(6);
	zassert_equal(sent_count, 0);

	link_set_ready(true);
	zassert_equal(sent_count, 3);
	zassert_equal(sent[0][1], EVT_DISMISS);
	zassert_equal(sent[0][5], 5);
	zassert_equal(sent[1][5], 6);
	const uint8_t hello[] = {0xc0, EVT_HELLO, TAG_VERSION, 1, 0, 2, TAG_BATTERY, 1, 0, 87};

	zassert_mem_equal(sent[2], hello, sizeof(hello));

	stubs_reset();
	link_set_ready(false);
	link_set_ready(true);
	zassert_equal(sent_count, 1, "sent once only");
}

ZTEST(link, test_failed_dismiss_is_retried_on_the_next_connection)
{
	transport_error = -ENOTCONN;
	link_dismiss(9);
	transport_error = 0;
	link_set_ready(false);
	link_set_ready(true);
	zassert_equal(sent[0][1], EVT_DISMISS);
	zassert_equal(sent[0][5], 9);
}

ZTEST(link, test_reply_event_bytes)
{
	const uint8_t expected[] = {0xc0, EVT_REPLY, TAG_ID, 4, 0, 0x44, 0x33, 0x22, 0x11,
				    TAG_INDEX, 1, 0, 1, TAG_KEY, 1, 0, 3};

	link_reply(0x11223344, 1, 3);
	zassert_equal(sent_len[0], sizeof(expected));
	zassert_mem_equal(sent[0], expected, sizeof(expected));
}

ZTEST(link, test_state_messages_and_disconnect)
{
	msg_begin(&m, CMD_PHONE_STATUS);
	msg_u8(&m, TAG_BATTERY, 150);
	msg_u8(&m, TAG_CHARGING, 1);
	zassert_ok(msg_send(&m, 20));

	msg_begin(&m, CMD_MEDIA);
	msg_str(&m, TAG_TITLE, "Song");
	msg_str(&m, TAG_ARTIST, "Artist");
	msg_u8(&m, TAG_PLAYING, 1);
	zassert_ok(msg_send(&m, 20));

	msg_begin(&m, CMD_CALL);
	msg_u32(&m, TAG_ID, 3);
	msg_u8(&m, TAG_ON, 1);
	msg_str(&m, TAG_TITLE, "Dana");
	zassert_ok(msg_send(&m, 20));

	link_get_state(&st);
	zassert_equal(st.battery, 100, "clamped");
	zassert_true(st.media_active && st.media_playing && st.call_active);
	zassert_str_equal(st.media_title, "Song", "a call must not touch the media title");
	zassert_str_equal(st.call_name, "Dana");

	link_call_action(CALL_DECLINE);
	link_get_state(&st);
	zassert_false(st.call_active);

	msg_begin(&m, CMD_MEDIA);
	zassert_ok(msg_send(&m, 20));
	link_get_state(&st);
	zassert_false(st.media_active);

	msg_begin(&m, CMD_FIND_WATCH);
	msg_u8(&m, TAG_ON, 1);
	msg_send(&m, 20);
	link_set_ready(false);
	link_get_state(&st);
	zassert_false(st.find_watch || st.battery_known || st.ready);
}

ZTEST(link, test_time)
{
	struct tm t;
	const uint8_t minus_5h[] = {0xd4, 0xfe};

	msg_begin(&m, CMD_TIME);
	zassert_equal(msg_send(&m, 20), -EINVAL);

	msg_begin(&m, CMD_TIME);
	msg_u32(&m, TAG_TIME, 1798034580); /* 2026-12-23 14:03 UTC */
	msg_add(&m, TAG_TZ, minus_5h, 2);
	zassert_ok(msg_send(&m, 20));
	zassert_within(timekeeping_now(), 1798034580, 1);
	zassert_true(timekeeping_local(1798034580, &t));
	zassert_equal(t.tm_hour, 9);
	zassert_equal(t.tm_mday, 23);
}

ZTEST(link, test_phone_reports_that_it_stopped_ringing)
{
	link_find_phone(true);
	link_get_state(&st);
	zassert_true(st.finding_phone);

	/* A battery update says nothing about the ringing */
	msg_begin(&m, CMD_PHONE_STATUS);
	msg_u8(&m, TAG_BATTERY, 80);
	zassert_ok(msg_send(&m, 20));
	link_get_state(&st);
	zassert_true(st.finding_phone);

	msg_begin(&m, CMD_PHONE_STATUS);
	msg_u8(&m, TAG_ON, 0);
	zassert_ok(msg_send(&m, 20));
	link_get_state(&st);
	zassert_false(st.finding_phone);
	zassert_equal(st.battery, 80);
}

/* The example in docs/protocol.md. ProtocolTest.kt checks that the app sends it. */
ZTEST(link, test_the_specification_example)
{
	const uint8_t frame[] = {0xc0, 0x01, 0x01, 0x04, 0x00, 0x44, 0x33, 0x22, 0x11, 0x02, 0x04,
				 0x00, 0xe8, 0x03, 0x00, 0x00, 0x03, 0x01, 0x00, 0x01, 0x04, 0x01,
				 0x00, 0x01, 0x05, 0x02, 0x00, 0x57, 0x41, 0x06, 0x06, 0x00, 0xd7,
				 0x90, 0xd7, 0x9e, 0xd7, 0x90, 0x07, 0x02, 0x00, 0x48, 0x69, 0x08,
				 0x03, 0x00, 0x01, 0x52, 0x65};

	zassert_ok(link_receive(frame, sizeof(frame)));
	zassert_true(notif_store_get(0, &n));
	zassert_equal(n.id, 0x11223344);
	zassert_equal(n.time, 1000);
	zassert_equal(n.category, NOTIF_CAT_MESSAGE);
	zassert_true(n.priority);
	zassert_str_equal(n.app, "WA");
	zassert_str_equal(n.title, "אמא");
	zassert_str_equal(n.text, "Hi");
	zassert_equal(n.action_count, 1);
	zassert_true(n.actions[0].is_reply);
	zassert_str_equal(n.actions[0].title, "Re");
}
