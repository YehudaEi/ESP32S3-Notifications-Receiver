/* Runs the real Bluetooth and link code, with the UI and battery replaced */
#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>

#include "babblekit/testcase.h"
#include "bluetooth/bluetooth.h"
#include "bs_pc_backchannel.h"
#include "bstests.h"
#include "link/link.h"
#include "notifications/notifications.h"
#include "shared.h"
#include "ui/ui_events.h"

static K_EVENT_DEFINE(events);
static atomic_t link_updates;

void ui_post(uint32_t bits)
{
	if (bits & UI_EVT_LINK) {
		/* Bluetooth that restarts itself forever would hang the simulation */
		TEST_ASSERT(atomic_inc(&link_updates) < 1000, "Bluetooth is looping");
	}
	k_event_post(&events, bits);
}

int battery_percent(void)
{
	return 55;
}

#define WAIT(cond, what)                                                                           \
	do {                                                                                       \
		int left = 4000;                                                                    \
		while (!(cond) && left-- > 0) {                                                    \
			k_msleep(5);                                                               \
		}                                                                                  \
		TEST_ASSERT(cond, "timeout: " what);                                               \
	} while (0)

/* The user reads the code off the watch and types it on the phone */
static void show_passkey(uint32_t channel)
{
	WAIT(bluetooth_passkey() >= 0, "passkey shown");
	uint32_t code = bluetooth_passkey();

	bs_bc_send_msg(channel, (uint8_t *)&code, sizeof(code));
}

static void test_watch_at(bool far)
{
	static struct notification n;
	uint32_t phone_channel;
	uint32_t devices[] = {DEV_PHONE};
	uint32_t channels[] = {0};
	uint32_t *ids = bs_open_back_channel(DEV_WATCH, devices, channels, 1);

	TEST_ASSERT(ids != NULL);
	phone_channel = ids[0];

	TEST_ASSERT(settings_subsys_init() == 0);
	TEST_ASSERT(bluetooth_init() == 0);
	TEST_ASSERT(!bluetooth_is_paired());

	/* 1. A wrong code does not pair */
	show_passkey(phone_channel);
	WAIT(bluetooth_passkey() < 0, "wrong code ends the pairing");
	TEST_ASSERT(!bluetooth_is_paired());
	TEST_ASSERT(notif_store_count() == 0, "a write got in without pairing");

	/* 2. The right one does */
	show_passkey(phone_channel);
	WAIT(bluetooth_state() == BT_STATE_READY, "ready");
	TEST_ASSERT(bluetooth_is_paired());
	TEST_ASSERT(bluetooth_passkey() < 0, "the code is still on the screen");

	/* 3. A long notification arrives whole */
	WAIT(notif_store_count() == 1, "notification");
	notif_store_get(0, &n);
	TEST_ASSERT(n.id == TEST_ID);
	TEST_ASSERT(strcmp(n.title, TEST_TITLE) == 0);
	TEST_ASSERT(strcmp(n.text, TEST_TEXT) == 0, "got %s", n.text);

	/* It is decided from the second reading on, after 5 seconds */
	k_sleep(K_SECONDS(7));
	TEST_ASSERT(bluetooth_state() == BT_STATE_READY, "the phone left too early");
	TEST_ASSERT(bluetooth_signal_weak() == far, "signal strength");

	/* The phone is about to leave. The UI thread must not wait for the radio */
	int64_t start = k_uptime_get();
	int failed = 0;

	for (int i = 0; i < 40; i++) {
		failed += link_media_key(MEDIA_VOLUME_UP) != 0;
	}
	TEST_ASSERT(k_uptime_get() - start < 100, "sending blocked for %lld ms",
		    k_uptime_get() - start);
	TEST_ASSERT(failed > 0 && failed < 40, "%d of 40 failed", failed);
	k_msleep(500);
	TEST_ASSERT(link_media_key(MEDIA_VOLUME_UP) == 0, "the buffers did not come back");

	/* 4. Deleted out of range: the phone hears about it on reconnection */
	WAIT(bluetooth_state() == BT_STATE_ADVERTISING, "disconnected");
	TEST_ASSERT(!bluetooth_signal_weak(), "a weak signal without a connection");
	for (int i = 0; i < TEST_DISMISSED; i++) {
		link_dismiss(i, 0);
	}
	link_dismiss(TEST_ID, 0);
	/* The subscription is back at once, the encryption and the phone's attention not yet */
	WAIT(bluetooth_state() == BT_STATE_CONNECTED, "reconnection");
	TEST_ASSERT(link_reply(1, 0, 0) != 0, "sent before the link was ready");
	TEST_ASSERT(transport_send((const uint8_t[]){0xc0, EVT_REPLY}, 2, 0) != 0,
		    "the stack sent it on a link without encryption");
	WAIT(bluetooth_state() == BT_STATE_READY, "bonded reconnection");
	TEST_ASSERT(bluetooth_passkey() < 0, "a bonded phone must not need a code");
	WAIT(bluetooth_state() == BT_STATE_ADVERTISING, "second disconnection");

	/* 5. A stranger cannot pair while a phone is paired */
	k_event_clear(&events, UI_EVT_PAIR_REJECTED);
	TEST_ASSERT(k_event_wait(&events, UI_EVT_PAIR_REJECTED, false, K_SECONDS(20)) != 0,
		    "the stranger was not rejected");
	TEST_ASSERT(bluetooth_passkey() < 0, "a code was shown to a stranger");
	TEST_ASSERT(bluetooth_is_paired());
	WAIT(bluetooth_state() == BT_STATE_ADVERTISING, "stranger gone");

	/* 6. Forgetting the phone opens the watch for a new one */
	n.id = TEST_ID;
	notif_store_put(&n);
	bluetooth_forget_phone();
	WAIT(!bluetooth_is_paired(), "bond removed");
	TEST_ASSERT(notif_store_count() == 0, "notifications of the forgotten phone");

	TEST_PASS("watch");
}

static void test_watch(void)
{
	test_watch_at(false);
}

static void test_watch_far(void)
{
	test_watch_at(true);
}

/* The phone goes out of range, and for some seconds the watch does not know */
static void test_watch_lost(void)
{
	uint32_t devices[] = {DEV_PHONE};
	uint32_t channels[] = {0};
	uint32_t *ids = bs_open_back_channel(DEV_WATCH, devices, channels, 1);

	TEST_ASSERT(ids != NULL);
	TEST_ASSERT(settings_subsys_init() == 0);
	TEST_ASSERT(bluetooth_init() == 0);
	show_passkey(ids[0]);
	WAIT(bluetooth_state() == BT_STATE_READY, "ready");

	TEST_ASSERT(link_reply(1, 0, 0) == 0);
	TEST_ASSERT(k_event_wait(&events, UI_EVT_ANSWER_SENT, false, K_SECONDS(5)) != 0,
		    "the phone has it, and the watch does not say so");
	k_event_clear(&events, UI_EVT_ANSWER_SENT);

	k_sleep(K_SECONDS(1)); /* gone by now */
	TEST_ASSERT(bluetooth_state() == BT_STATE_READY, "noticed too early to test this");
	TEST_ASSERT(link_reply(2, 0, 0) == 0);
	TEST_ASSERT(k_event_wait(&events, UI_EVT_ANSWER_LOST, false, K_SECONDS(20)) != 0,
		    "a lost reply was not reported");
	TEST_ASSERT(k_event_test(&events, UI_EVT_ANSWER_SENT) == 0,
		    "a reply that nobody received was reported as sent");
	TEST_PASS("watch_lost");
}

/* No phone around for longer than the fast advertising lasts */
static void test_watch_alone(void)
{
	TEST_ASSERT(settings_subsys_init() == 0);
	TEST_ASSERT(bluetooth_init() == 0);
	k_sleep(K_SECONDS(80));
	TEST_ASSERT(bluetooth_state() == BT_STATE_ADVERTISING);
	/* Once fast, once slow */
	TEST_ASSERT(atomic_get(&link_updates) == 2, "advertising started %ld times",
		    atomic_get(&link_updates));
	TEST_PASS("watch_alone");
}

static const struct bst_test_instance tests[] = {
	{.test_id = "watch", .test_main_f = test_watch},
	{.test_id = "watch_far", .test_main_f = test_watch_far},
	{.test_id = "watch_lost", .test_main_f = test_watch_lost},
	{.test_id = "watch_alone", .test_main_f = test_watch_alone},
	BSTEST_END_MARKER,
};

static struct bst_test_list *install(struct bst_test_list *list)
{
	return bst_add_tests(list, tests);
}

bst_test_install_t test_installers[] = {install, NULL};

int main(void)
{
	bst_main();
	return 0;
}
