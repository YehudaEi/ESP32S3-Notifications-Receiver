#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

#include "link/link.h"
#include "notifications/icons.h"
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

ZTEST(link, test_long_title)
{
	char title[241] = "";

	/* 120 Hebrew letters of two bytes. 95 fit, and the last is not cut in half */
	for (int i = 0; i < 120; i++) {
		strcat(title, "ש");
	}
	msg_begin(&m, CMD_NOTIFY);
	msg_u32(&m, TAG_ID, 7);
	msg_str(&m, TAG_TITLE, title);
	zassert_ok(msg_send(&m, 20));
	zassert_true(notif_store_get(0, &n));
	title[190] = '\0';
	zassert_str_equal(n.title, title);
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
	link_dismiss(5, 0);
	link_dismiss(6, 0);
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
	link_dismiss(9, 0);
	transport_error = 0;
	link_set_ready(false);
	link_set_ready(true);
	zassert_equal(sent[0][1], EVT_DISMISS);
	zassert_equal(sent[0][5], 9);
}

ZTEST(link, test_nothing_is_lost_when_the_buffers_run_out)
{
	int events = 0;
	int calls = 0;

	link_set_ready(false);
	for (int i = 0; i < 20; i++) {
		link_dismiss(100 + i, 7);
	}
	stubs_reset();
	do {
		sent_room = 3;
		calls++;
	} while (link_set_ready(true) != 0 && calls < 20);

	zassert_equal(sent_count, 21);
	for (; events < 20; events++) {
		zassert_equal(sent[events][1], EVT_DISMISS);
		zassert_equal(sent[events][5], 100 + events, "each one once, in order");
	}
	zassert_equal(sent[20][1], EVT_HELLO, "and only then hello");
}

ZTEST(link, test_dismiss_waits_for_a_free_buffer)
{
	sent_room = 0;
	link_dismiss(9, 1);
	zassert_equal(sent_count, 0);
	sent_room = 1;
	k_sleep(K_SECONDS(2));
	zassert_equal(sent_count, 1, "nothing else happened that would send it");
	zassert_equal(sent[0][1], EVT_DISMISS);
}

ZTEST(link, test_dismiss_lost_on_the_way_is_sent_again)
{
	transport_loses = true;
	link_dismiss(5, 1);
	link_dismiss(6, 1);
	zassert_equal(sent_count, 2, "each one once on a connection");
	link_delivered(last_sent_token); /* 6 arrived after all */
	link_set_ready(false);
	stubs_reset();
	link_set_ready(true);
	zassert_equal(sent_count, 2);
	zassert_equal(sent[0][5], 5);
	zassert_equal(sent[1][1], EVT_HELLO);
}

ZTEST(link, test_answer_is_reported_when_it_arrives)
{
	transport_loses = true;
	zassert_ok(link_reply(1, 0, 0));
	zassert_false(posted & (UI_EVT_ANSWER_SENT | UI_EVT_ANSWER_LOST), "not known yet");
	link_delivered(last_sent_token);
	zassert_true(posted & UI_EVT_ANSWER_SENT);

	posted = 0;
	zassert_ok(link_action(1, 0));
	link_set_ready(false);
	zassert_true(posted & UI_EVT_ANSWER_LOST);
	zassert_false(posted & UI_EVT_ANSWER_SENT);
}

/* The transport may already work, while the phone does not listen yet */
ZTEST(link, test_nothing_the_user_does_is_sent_before_the_link_is_ready)
{
	link_set_ready(false);
	zassert_not_ok(link_reply(1, 0, 0));
	zassert_not_ok(link_action(1, 0));
	zassert_not_ok(link_call_action(CALL_ANSWER));
	zassert_not_ok(link_media_key(MEDIA_NEXT));
	zassert_not_ok(link_find_phone(true));
	zassert_not_ok(link_dismiss_all());
	link_stop_find_watch();
	zassert_equal(sent_count, 0);
	link_set_ready(true);
	stubs_reset();
	link_stop_find_watch();
	zassert_equal(sent[0][1], EVT_WATCH_FOUND);
}

ZTEST(link, test_dismiss_says_which_content_was_seen)
{
	const uint8_t expected[] = {0xc0, EVT_DISMISS, TAG_ID, 4, 0, 5, 0, 0, 0,
				    TAG_REVISION, 4, 0, 0x44, 0x33, 0x22, 0x11};

	link_dismiss(5, 0x11223344);
	zassert_equal(sent_len[0], sizeof(expected));
	zassert_mem_equal(sent[0], expected, sizeof(expected));
}

/* The phone hides the content, so every message in a chat looks the same */
ZTEST(link, test_new_revision_of_the_same_text_alerts)
{
	build_notify(7, 0, "New notification");
	msg_u32(&m, TAG_REVISION, 1);
	msg_send(&m, 20);
	posted = 0;
	msg_send(&m, 20);
	zassert_false(posted & UI_EVT_ALERT);
	build_notify(7, 0, "New notification");
	msg_u32(&m, TAG_REVISION, 2);
	msg_send(&m, 20);
	zassert_true(posted & UI_EVT_ALERT);
	zassert_false(posted & UI_EVT_ALERT_PRIORITY);
	build_notify(8, NOTIFY_FLAG_PRIORITY, "a");
	msg_send(&m, 20);
	zassert_true(posted & UI_EVT_ALERT_PRIORITY);
}

ZTEST(link, test_forgetting_the_phone_leaves_nothing_of_it)
{
	link_set_ready(false);
	build_notify(7, 0, "private");
	msg_send(&m, 20);
	link_dismiss(8, 0);
	msg_begin(&m, CMD_REPLIES);
	msg_str(&m, TAG_REPLY, "yes");
	msg_send(&m, 20);

	link_forget();
	zassert_equal(notif_store_count(), 0);
	link_get_state(&st);
	zassert_equal(st.reply_count, 0);
	stubs_reset();
	link_set_ready(true);
	zassert_equal(sent_count, 1, "the next phone gets only a hello");
	zassert_equal(sent[0][1], EVT_HELLO);
}

static uint8_t pixels[ICON_BYTES];

static int send_icon(uint32_t id, uint8_t fill, size_t len)
{
	memset(pixels, fill, sizeof(pixels));
	msg_begin(&m, CMD_ICON);
	msg_u32(&m, TAG_ICON, id);
	msg_add(&m, TAG_PIXELS, pixels, len);
	return msg_send(&m, 244);
}

ZTEST(link, test_icon_is_asked_for_once_and_kept)
{
	const uint8_t expected[] = {0xc0, EVT_ICON, TAG_ICON, 4, 0, 0x44, 0x33, 0x22, 0x11};

	msg_begin(&m, CMD_NOTIFY);
	msg_u32(&m, TAG_ID, 7);
	msg_u32(&m, TAG_ICON, 0x11223344);
	zassert_ok(msg_send(&m, 20));
	notif_store_get(0, &n);
	zassert_equal(n.icon, 0x11223344);
	zassert_false(icons_get(n.icon, pixels));

	link_need_icon(n.icon);
	link_need_icon(n.icon);
	zassert_equal(sent_count, 1, "a redraw does not ask again");
	zassert_mem_equal(sent[0], expected, sizeof(expected));

	/* The answer was lost with the link */
	link_set_ready(false);
	link_set_ready(true);
	stubs_reset();
	link_need_icon(n.icon);
	zassert_equal(sent_count, 1);

	posted = 0;
	zassert_ok(send_icon(n.icon, 0xa5, ICON_BYTES));
	zassert_true(posted & UI_EVT_NOTIFS, "the screen would keep the dot");
	memset(pixels, 0, sizeof(pixels));
	zassert_true(icons_get(n.icon, pixels));
	zassert_equal(pixels[0], 0xa5);
	zassert_equal(pixels[ICON_BYTES - 1], 0xa5);
	link_forget();
	zassert_false(icons_get(n.icon, pixels), "it tells what the last owner had");
}

ZTEST(link, test_icon_that_was_not_sent_is_asked_for_later)
{
	transport_error = -ENOBUFS;
	link_need_icon(5);
	transport_error = 0;
	link_need_icon(5);
	zassert_equal(sent_count, 1);
}

ZTEST(link, test_icon_that_did_not_come_is_asked_for_after_a_sync)
{
	link_need_icon(9);
	msg_begin(&m, CMD_SYNC_BEGIN);
	zassert_ok(msg_send(&m, 20));
	msg_begin(&m, CMD_SYNC_END);
	zassert_ok(msg_send(&m, 20));
	link_need_icon(9);
	zassert_equal(sent_count, 2);
}

static void answer_with_icon(void)
{
	send_icon(8, 1, ICON_BYTES);
}

ZTEST(link, test_icon_that_was_dropped_is_asked_for_again)
{
	on_sent = answer_with_icon; /* also when the answer is quicker than the asking */
	link_need_icon(8);
	on_sent = NULL;
	icons_clear();
	link_need_icon(8);
	zassert_equal(sent_count, 2);
}

ZTEST(link, test_icon_of_a_wrong_size_is_refused)
{
	zassert_not_ok(send_icon(6, 1, ICON_BYTES - 1));
	zassert_not_ok(send_icon(6, 1, 0));
	zassert_not_ok(send_icon(0, 1, ICON_BYTES), "0 means that there is none");
	zassert_false(icons_get(6, pixels));
	zassert_false(icons_get(0, pixels));
}

ZTEST(link, test_icons_that_are_in_use_stay)
{
	for (uint32_t id = 1; id <= 40; id++) {
		zassert_ok(send_icon(id, id, ICON_BYTES));
		zassert_true(icons_get(1, pixels), "after %u", id);
		zassert_equal(pixels[0], 1);
	}
	zassert_true(icons_get(40, pixels));
	zassert_equal(pixels[0], 40);
	zassert_false(icons_get(2, pixels));
}

ZTEST(link, test_what_was_not_sent_changes_nothing)
{
	build_notify(7, 0, "a");
	msg_send(&m, 20);
	msg_begin(&m, CMD_CALL);
	msg_u32(&m, TAG_ID, 3);
	msg_u8(&m, TAG_ON, 1);
	msg_send(&m, 20);

	transport_error = -ENOBUFS;
	zassert_not_ok(link_call_action(CALL_DECLINE));
	zassert_not_ok(link_media_key(MEDIA_NEXT));
	zassert_not_ok(link_find_phone(true));
	zassert_not_ok(link_dismiss_all());
	link_get_state(&st);
	zassert_true(st.call_active, "it still rings");
	zassert_false(st.finding_phone);
	zassert_equal(notif_store_count(), 1);

	transport_error = 0;
	zassert_ok(link_dismiss_all());
	zassert_equal(sent[0][1], EVT_DISMISS_ALL);
	zassert_equal(notif_store_count(), 0);
}

ZTEST(link, test_failed_reply_and_action_are_reported)
{
	zassert_ok(link_reply(1, 0, 0));
	zassert_ok(link_action(1, 0));
	transport_error = -ENOTCONN;
	zassert_not_ok(link_reply(1, 0, 0));
	zassert_not_ok(link_action(1, 0));
}

ZTEST(link, test_language_follows_the_phone)
{
	msg_begin(&m, CMD_PHONE_STATUS);
	msg_u8(&m, TAG_LANGUAGE, LANGUAGE_HEBREW);
	zassert_ok(msg_send(&m, 20));
	/* Older messages do not say, and change nothing */
	msg_begin(&m, CMD_PHONE_STATUS);
	msg_u8(&m, TAG_BATTERY, 80);
	zassert_ok(msg_send(&m, 20));
	link_get_state(&st);
	zassert_equal(st.language, LANGUAGE_HEBREW);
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
	msg_u8(&m, TAG_VOLUME, 130);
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
	zassert_true(st.volume_known);
	zassert_equal(st.volume, 100, "clamped");

	link_call_action(CALL_DECLINE);
	link_get_state(&st);
	zassert_false(st.call_active);

	msg_begin(&m, CMD_MEDIA);
	zassert_ok(msg_send(&m, 20));
	link_get_state(&st);
	zassert_false(st.media_active);
	zassert_false(st.volume_known, "an app that does not send it");

	msg_begin(&m, CMD_MEDIA);
	msg_u8(&m, TAG_VOLUME, 30);
	zassert_ok(msg_send(&m, 20));
	link_get_state(&st);
	zassert_true(st.volume_known && st.volume == 30 && !st.media_active);
	zassert_equal(st.media_duration, 0, "it belonged to the song before");

	msg_begin(&m, CMD_FIND_WATCH);
	msg_u8(&m, TAG_ON, 1);
	msg_send(&m, 20);
	link_set_ready(false);
	link_get_state(&st);
	zassert_false(st.find_watch || st.battery_known || st.ready);
}

/* The phone tells the position only when something changes */
static uint32_t song_position(uint32_t position, uint16_t speed, int seconds)
{
	struct msg m;
	struct phone_state st;
	const uint8_t speed_le[] = {speed & 0xff, speed >> 8};

	msg_begin(&m, CMD_MEDIA);
	msg_str(&m, TAG_TITLE, "Song");
	msg_u32(&m, TAG_POSITION, position);
	msg_u32(&m, TAG_DURATION, 200000);
	msg_add(&m, TAG_SPEED, speed_le, sizeof(speed_le));
	zassert_ok(msg_send(&m, 20));
	k_sleep(K_SECONDS(seconds));
	link_get_state(&st);
	return link_media_position(&st);
}

/* Kept for later like a delete, and never mistaken for one */
ZTEST(link, test_hide_is_not_a_delete)
{
	link_set_ready(false);
	stubs_reset();
	link_hide(5, 0x11223344);
	link_dismiss(6, 1);
	zassert_not_ok(link_hide_all());
	zassert_equal(sent_count, 0);

	link_set_ready(true);
	zassert_equal(sent[0][1], EVT_HIDE);
	zassert_equal(sent[0][5], 5);
	zassert_equal(sent[1][1], EVT_DISMISS);
	zassert_ok(link_hide_all());
	zassert_equal(sent[sent_count - 1][1], EVT_HIDE_ALL);
	zassert_equal(notif_store_count(), 0);
}

ZTEST(link, test_song_goes_on_by_itself)
{
	uint32_t normal = song_position(60000, 100, 10);
	uint32_t fast = song_position(60000, 150, 10);
	uint32_t paused = song_position(60000, 0, 10);
	uint32_t end = song_position(195000, 100, 10);

	zassert_within(normal, 70000, 50);
	zassert_within(fast, 75000, 50, "a podcast at 1.5");
	zassert_equal(paused, 60000);
	zassert_equal(end, 200000, "not past the end");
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
				 0x00, 0xe8, 0x03, 0x00, 0x00, 0x13, 0x04, 0x00, 0x05, 0x00, 0x00,
				 0x00, 0x03, 0x01, 0x00, 0x01, 0x04, 0x01, 0x00, 0x01, 0x05, 0x02,
				 0x00, 0x57, 0x41, 0x06, 0x06, 0x00, 0xd7, 0x90, 0xd7, 0x9e, 0xd7,
				 0x90, 0x07, 0x02, 0x00, 0x48, 0x69, 0x08, 0x03, 0x00, 0x01, 0x52,
				 0x65};

	zassert_ok(link_receive(frame, sizeof(frame)));
	zassert_true(notif_store_get(0, &n));
	zassert_equal(n.id, 0x11223344);
	zassert_equal(n.time, 1000);
	zassert_equal(n.revision, 5);
	zassert_equal(n.category, NOTIF_CAT_MESSAGE);
	zassert_true(n.priority);
	zassert_str_equal(n.app, "WA");
	zassert_str_equal(n.title, "אמא");
	zassert_str_equal(n.text, "Hi");
	zassert_equal(n.action_count, 1);
	zassert_true(n.actions[0].is_reply);
	zassert_str_equal(n.actions[0].title, "Re");
}
