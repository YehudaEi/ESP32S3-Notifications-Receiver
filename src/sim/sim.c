/*
 * Plays the phone from the shell: "phone demo", "phone notify ...". Messages go
 * through the real protocol in 20 byte frames, so the whole receive path runs.
 * Always in the simulator, optional on hardware (CONFIG_APP_SIM=y).
 */
#include "sim/sim.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/byteorder.h>

#include "bluetooth/bluetooth.h"
#include "link/link.h"
#include "notifications/icons.h"
#include "notifications/notifications.h"
#include "ui/ui_events.h"

LOG_MODULE_REGISTER(sim, LOG_LEVEL_INF);

#define FRAME 20
#define DEMO_EPOCH 1798034580U /* a fixed moment, so screenshots are comparable */

static K_MUTEX_DEFINE(phone_lock); /* from begin() to finish() */
static uint8_t msg[PROTO_MAX_MESSAGE];
static size_t msg_len;
static uint32_t next_id = 1000;
static bool link_up = true;
static atomic_t icon_wanted;

static void begin(enum proto_cmd cmd)
{
	k_mutex_lock(&phone_lock, K_FOREVER);
	msg[0] = cmd;
	msg_len = 1;
}

static void add(enum proto_tag tag, const void *value, size_t len)
{
	if (msg_len + 3 + len > sizeof(msg)) {
		return;
	}
	msg[msg_len++] = tag;
	sys_put_le16(len, &msg[msg_len]);
	msg_len += 2;
	memcpy(&msg[msg_len], value, len);
	msg_len += len;
}

static void add_u8(enum proto_tag tag, uint8_t v)
{
	add(tag, &v, 1);
}

static void add_u32(enum proto_tag tag, uint32_t v)
{
	uint8_t b[4];

	sys_put_le32(v, b);
	add(tag, b, sizeof(b));
}

static void add_str(enum proto_tag tag, const char *s)
{
	add(tag, s, strlen(s));
}

static void add_action(const char *title, bool reply)
{
	uint8_t b[32];
	size_t n = MIN(strlen(title), sizeof(b) - 1);

	b[0] = reply ? ACTION_FLAG_REPLY : 0;
	memcpy(&b[1], title, n);
	add(TAG_ACTION, b, n + 1);
}

static void finish(void)
{
	uint8_t frame[FRAME];
	uint8_t seq = 0;

	for (size_t off = 0; off < msg_len; off += FRAME - 1) {
		size_t n = MIN(msg_len - off, FRAME - 1);

		frame[0] = (off == 0 ? PROTO_FRAME_FIRST : 0) |
			   (off + n == msg_len ? PROTO_FRAME_LAST : 0) | (seq++ & PROTO_SEQ_MASK);
		memcpy(&frame[1], &msg[off], n);
		link_receive(frame, n + 1);
	}
	k_mutex_unlock(&phone_lock);
}

/* What the phone would draw for an app, or 0. As if some have no icon. */
static uint32_t icon_of(const char *app)
{
	return strncmp(app, "WhatsApp", 8) == 0 ? 0x25d366 : strcmp(app, "Gmail") == 0 ? 0xea4335 : 0;
}

/* A disc in the color that the id is, with a white one inside */
static void send_icon(struct k_work *work)
{
	static uint8_t pixels[ICON_BYTES];
	uint32_t id = atomic_get(&icon_wanted);
	uint16_t color = (id >> 19 & 0x1f) << 11 | (id >> 10 & 0x3f) << 5 | (id >> 3 & 0x1f);

	for (int i = 0; i < ICON_SIZE * ICON_SIZE; i++) {
		int x = 2 * (i % ICON_SIZE) + 1 - ICON_SIZE;
		int y = 2 * (i / ICON_SIZE) + 1 - ICON_SIZE;
		int d = x * x + y * y;

		sys_put_le16(d < 64 ? 0xffff : d < ICON_SIZE * ICON_SIZE ? color : 0, &pixels[2 * i]);
	}
	begin(CMD_ICON);
	add_u32(TAG_ICON, id);
	add(TAG_PIXELS, pixels, sizeof(pixels));
	finish();
}
static K_WORK_DEFINE(icon_work, send_icon);

static void notify(uint32_t id, uint32_t when, uint8_t category, uint8_t flags, const char *app,
		   const char *title, const char *text, bool reply)
{
	begin(CMD_NOTIFY);
	add_u32(TAG_ID, id);
	add_u32(TAG_TIME, when);
	add_u8(TAG_CATEGORY, category);
	add_u8(TAG_FLAGS, flags);
	add_u32(TAG_ICON, icon_of(app));
	add_str(TAG_APP, app);
	add_str(TAG_TITLE, title);
	add_str(TAG_TEXT, text);
	if (reply) {
		add_action("השב", true);
		add_action("סמן כנקרא", false);
	}
	finish();
}

static void media(uint8_t volume)
{
	uint8_t speed[2];

	begin(CMD_MEDIA);
	add_str(TAG_TITLE, "ירושלים של זהב");
	add_str(TAG_ARTIST, "שולי נתן");
	add_u8(TAG_PLAYING, 1);
	add_u8(TAG_VOLUME, volume);
	add_u32(TAG_POSITION, 83000);
	add_u32(TAG_DURATION, 225000);
	sys_put_le16(100, speed);
	add(TAG_SPEED, speed, sizeof(speed));
	finish();
}

static int cmd_replies(const struct shell *sh, size_t argc, char **argv)
{
	begin(CMD_REPLIES);
	for (size_t i = 1; i < argc; i++) {
		add_str(TAG_REPLY, argv[i]);
	}
	finish();
	return 0;
}

static int cmd_volume(const struct shell *sh, size_t argc, char **argv)
{
	media(atoi(argv[1]));
	return 0;
}

static int cmd_demo(const struct shell *sh, size_t argc, char **argv)
{
	uint8_t tz[2];

	begin(CMD_TIME);
	add_u32(TAG_TIME, DEMO_EPOCH);
	sys_put_le16(120, tz);
	add(TAG_TZ, tz, sizeof(tz));
	finish();

	begin(CMD_PHONE_STATUS);
	add_u8(TAG_BATTERY, 76);
	add_u8(TAG_CHARGING, 0);
	finish();

	begin(CMD_REPLIES);
	add_str(TAG_REPLY, "כן 👍🏻");
	add_str(TAG_REPLY, "לא");
	add_str(TAG_REPLY, "בדרך");
	add_str(TAG_REPLY, "אחזור אליך");
	add_str(TAG_REPLY, "OK, thanks!");
	finish();

	media(60);

	begin(CMD_SYNC_BEGIN);
	finish();
	notify(1, DEMO_EPOCH - 60, NOTIF_CAT_MESSAGE, NOTIFY_FLAG_SILENT, "WhatsApp", "אמא",
	       "היי מותק! 😊❤️ תתקשר אליי עד 18:30 למספר 054-1234567, ואל תשכח את Google Maps", true);
	notify(2, DEMO_EPOCH - 1800, NOTIF_CAT_EMAIL, NOTIFY_FLAG_SILENT, "Gmail", "Boss",
	       "Meeting tomorrow at 9 AM. Please prepare the quarterly report and bring all "
	       "necessary documents. This is very important for our Q4 planning.",
	       false);
	notify(3, DEMO_EPOCH - 90000, NOTIF_CAT_CALENDAR, NOTIFY_FLAG_SILENT | NOTIFY_FLAG_PRIORITY,
	       "Calendar", "יום העצמאות 🇮🇱", "מחר, 10:30 - 23:00 🎉🍖🔥", false);
	begin(CMD_SYNC_END);
	finish();
	return 0;
}

static int cmd_notify(const struct shell *sh, size_t argc, char **argv)
{
	next_id++;
	notify(next_id, DEMO_EPOCH + next_id, NOTIF_CAT_MESSAGE,
	       argc > 4 ? strtoul(argv[4], NULL, 0) : 0, argv[1], argv[2], argv[3], true);
	return 0;
}

static int cmd_update(const struct shell *sh, size_t argc, char **argv)
{
	uint32_t id = strtoul(argv[1], NULL, 0);

	notify(id, DEMO_EPOCH + 1, NOTIF_CAT_MESSAGE, 0, "Chat", "Update", argv[2], true);
	return 0;
}

static int cmd_remove(const struct shell *sh, size_t argc, char **argv)
{
	begin(CMD_REMOVE);
	add_u32(TAG_ID, strtoul(argv[1], NULL, 0));
	finish();
	return 0;
}

static int cmd_language(const struct shell *sh, size_t argc, char **argv)
{
	begin(CMD_PHONE_STATUS);
	add_u8(TAG_LANGUAGE, strcmp(argv[1], "he") == 0 ? LANGUAGE_HEBREW : LANGUAGE_ENGLISH);
	finish();
	return 0;
}

/* On the shell thread, below the UI thread: it returns when the UI has caught up */
static int cmd_wait(const struct shell *sh, size_t argc, char **argv)
{
	k_msleep(atoi(argv[1]));
	shell_print(sh, "waited %s", argv[2]);
	return 0;
}

#if DT_HAS_CHOSEN(zephyr_touch)
static void touch(int x, int y, bool on)
{
	const struct device *dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_touch));

	input_report_abs(dev, INPUT_ABS_X, x, false, K_FOREVER);
	input_report_abs(dev, INPUT_ABS_Y, y, false, K_FOREVER);
	input_report_key(dev, INPUT_BTN_TOUCH, on, true, K_FOREVER);
}

/* A finger that lasts as long as it should also when the computer is too busy */
static int cmd_touch(const struct shell *sh, size_t argc, char **argv)
{
	const int steps = 8;
	int v[5];

	for (int i = 0; i < 5; i++) {
		v[i] = atoi(argv[i + 1]);
	}
	touch(v[0], v[1], true);
	for (int i = 1; i <= steps; i++) {
		k_msleep(v[4] / steps);
		touch(v[0] + (v[2] - v[0]) * i / steps, v[1] + (v[3] - v[1]) * i / steps, true);
	}
	k_msleep(20);
	touch(v[2], v[3], false);
	return 0;
}
#endif

static int cmd_motion(const struct shell *sh, size_t argc, char **argv)
{
	ui_post(UI_EVT_MOTION);
	return 0;
}

static int cmd_link(const struct shell *sh, size_t argc, char **argv)
{
	link_up = strcmp(argv[1], "on") == 0;
	return 0;
}

static int cmd_call(const struct shell *sh, size_t argc, char **argv)
{
	begin(CMD_CALL);
	add_u32(TAG_ID, 77);
	add_u8(TAG_ON, argc > 1);
	if (argc > 1) {
		add_str(TAG_TITLE, argv[1]);
		add_str(TAG_APP, "Phone");
	}
	finish();
	return 0;
}

static int cmd_find(const struct shell *sh, size_t argc, char **argv)
{
	begin(CMD_FIND_WATCH);
	add_u8(TAG_ON, strcmp(argv[1], "on") == 0);
	finish();
	return 0;
}

static int cmd_list(const struct shell *sh, size_t argc, char **argv)
{
	static struct notification n;

	shell_print(sh, "%d notifications, %d unread", notif_store_count(), notif_store_unread());
	for (int i = 0; notif_store_get(i, &n); i++) {
		shell_print(sh, "%d id=%u read=%d %s | %s", i, n.id, n.read, n.app, n.title);
	}
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(phone_cmds,
	SHELL_CMD_ARG(demo, NULL, "Time, status, media and three notifications", cmd_demo, 1, 0),
	SHELL_CMD_ARG(notify, NULL, "<app> <title> <text> [flags]", cmd_notify, 4, 1),
	SHELL_CMD_ARG(update, NULL, "<id> <text> - new content for one", cmd_update, 3, 0),
	SHELL_CMD_ARG(remove, NULL, "<id> - read on the phone", cmd_remove, 2, 0),
	SHELL_CMD_ARG(language, NULL, "<he|en>", cmd_language, 2, 0),
	SHELL_CMD_ARG(wait, NULL, "<ms> <mark> - for scripts/simulator.py", cmd_wait, 3, 0),
#if DT_HAS_CHOSEN(zephyr_touch)
	SHELL_CMD_ARG(touch, NULL, "<x1> <y1> <x2> <y2> <ms>", cmd_touch, 6, 0),
#endif
	SHELL_CMD_ARG(motion, NULL, "The watch moved", cmd_motion, 1, 0),
	SHELL_CMD_ARG(link, NULL, "<on|off> - off: events fail to send", cmd_link, 2, 0),
	SHELL_CMD_ARG(call, NULL, "[name] - without a name the call ends", cmd_call, 1, 1),
	SHELL_CMD_ARG(replies, NULL, "<text>... - the quick replies", cmd_replies, 2, 5),
	SHELL_CMD_ARG(volume, NULL, "<percent> - changed on the phone", cmd_volume, 2, 0),
	SHELL_CMD_ARG(find, NULL, "<on|off>", cmd_find, 2, 0),
	SHELL_CMD_ARG(list, NULL, "What the watch holds", cmd_list, 1, 0),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(phone, &phone_cmds, "Simulated phone", NULL);

#ifndef CONFIG_BT

static int fake_passkey = -1;
static bool fake_weak;

static int cmd_signal(const struct shell *sh, size_t argc, char **argv)
{
	fake_weak = strcmp(argv[1], "weak") == 0;
	ui_post(UI_EVT_LINK);
	return 0;
}
SHELL_CMD_ARG_REGISTER(signal, NULL, "<weak|good>", cmd_signal, 2, 0);

static int cmd_pair(const struct shell *sh, size_t argc, char **argv)
{
	fake_passkey = argc > 1 ? atoi(argv[1]) : -1;
	ui_post(UI_EVT_PAIRING);
	return 0;
}
SHELL_CMD_REGISTER(pair, NULL, "[code] - show or hide the pairing screen", cmd_pair);

int transport_send(const uint8_t *data, size_t len, uint32_t token)
{
	if (!link_up) {
		return -ENOTCONN;
	}
	LOG_HEXDUMP_INF(&data[1], len - 1, "event to phone");
	if (data[1] == EVT_ICON) {
		atomic_set(&icon_wanted, sys_get_le32(&data[5]));
		k_work_submit(&icon_work);
	}
	if (token != 0) {
		link_delivered(token);
	}
	return 0;
}

int bluetooth_init(void)
{
	link_set_ready(true);
	return 0;
}

enum bt_state bluetooth_state(void)
{
	return BT_STATE_READY;
}

bool bluetooth_signal_weak(void)
{
	return fake_weak;
}

bool bluetooth_is_paired(void)
{
	return true;
}

int bluetooth_passkey(void)
{
	return fake_passkey;
}

void bluetooth_forget_phone(void)
{
	LOG_INF("forget phone");
}

#endif /* !CONFIG_BT */

void sim_init(void)
{
#ifndef CONFIG_BT
	cmd_demo(NULL, 0, NULL);
#endif
}
