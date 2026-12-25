#include "link/link.h"

#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include "battery/battery.h"
#include "notifications/icons.h"
#include "notifications/notifications.h"
#include "timekeeping/timekeeping.h"
#include "ui/ui_events.h"

LOG_MODULE_REGISTER(link, LOG_LEVEL_INF);

#define PENDING_DISMISS_MAX NOTIF_MAX

struct dismissal {
	enum proto_evt type; /* EVT_DISMISS or EVT_HIDE */
	uint32_t id;
	uint32_t revision;
	uint32_t token; /* of the last attempt to send it, 0 before that */
};

static struct proto_reassembler reassembler; /* transport thread only */
static struct notification incoming;         /* transport thread only, too big for its stack */

static K_MUTEX_DEFINE(lock); /* guards everything below */
static struct phone_state state;
static struct dismissal pending_dismiss[PENDING_DISMISS_MAX];
static int pending_dismiss_count;
static uint32_t last_token;
static uint32_t icon_asked;   /* the last one, so that a redraw does not ask again */
static uint32_t answer_token; /* a reply or an action that is on its way */

/* ---- Outgoing ---------------------------------------------------------- */

bool link_is_ready(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	bool ready = state.ready;

	k_mutex_unlock(&lock);
	return ready;
}

static int send_tracked(const struct proto_event *evt, uint32_t token)
{
	int err = transport_send(evt->buf, evt->len, token);

	if (err) {
		LOG_WRN("Event 0x%02x not sent (%d)", evt->buf[1], err);
	}
	return err;
}

static int send(const struct proto_event *evt)
{
	/* A known phone is subscribed as soon as it connects, before it listens and
	 * before the link is encrypted. Anything sent then is lost, or in the clear.
	 */
	return link_is_ready() ? send_tracked(evt, 0) : -ENOTCONN;
}

/* Never 0. Call with the lock held. */
static uint32_t new_token(void)
{
	if (++last_token == 0) {
		last_token = 1;
	}
	return last_token;
}

void link_delivered(uint32_t token)
{
	bool answered;

	k_mutex_lock(&lock, K_FOREVER);
	answered = token == answer_token;
	if (answered) {
		answer_token = 0;
	}
	for (int i = 0; i < pending_dismiss_count; i++) {
		if (pending_dismiss[i].token == token) {
			pending_dismiss_count--;
			memmove(&pending_dismiss[i], &pending_dismiss[i + 1],
				(pending_dismiss_count - i) * sizeof(pending_dismiss[0]));
			break;
		}
	}
	k_mutex_unlock(&lock);
	if (answered) {
		ui_post(UI_EVT_ANSWER_SENT);
	}
}

/* Reported to the UI when it arrives, or when the link is lost before that */
static int send_answer(const struct proto_event *evt)
{
	uint32_t token;
	int err;

	if (!link_is_ready()) {
		return -ENOTCONN;
	}
	k_mutex_lock(&lock, K_FOREVER);
	token = new_token();
	answer_token = token;
	k_mutex_unlock(&lock);

	err = send_tracked(evt, token);
	if (err) {
		k_mutex_lock(&lock, K_FOREVER);
		answer_token = 0;
		k_mutex_unlock(&lock);
	}
	return err;
}

static int send_plain(enum proto_evt type)
{
	struct proto_event evt;

	proto_event_init(&evt, type);
	return send(&evt);
}

/* Sends what was not tried on this connection yet. An entry stays until the phone
 * has it, because a lost link takes with it what was already handed to the radio.
 */
static int send_dismissals(void)
{
	while (true) {
		struct proto_event evt;
		struct dismissal *d = NULL;
		uint32_t token = 0;
		int err;

		k_mutex_lock(&lock, K_FOREVER);
		for (int i = 0; i < pending_dismiss_count && d == NULL; i++) {
			if (pending_dismiss[i].token == 0) {
				d = &pending_dismiss[i];
			}
		}
		if (d != NULL) {
			token = new_token();
			d->token = token;
			proto_event_init(&evt, d->type);
			proto_event_add(&evt, TAG_ID, d->id, 4);
			proto_event_add(&evt, TAG_REVISION, d->revision, 4);
		}
		k_mutex_unlock(&lock);
		if (token == 0) {
			return 0;
		}

		err = send_tracked(&evt, token);
		if (err) {
			k_mutex_lock(&lock, K_FOREVER);
			for (int i = 0; i < pending_dismiss_count; i++) {
				if (pending_dismiss[i].token == token) {
					pending_dismiss[i].token = 0;
				}
			}
			k_mutex_unlock(&lock);
			return err;
		}
	}
}

static void retry_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(retry_work, retry_handler);

/* A failure is a lack of buffers. A lost link sends them all again by itself. */
static void send_removals(void)
{
	if (link_is_ready() && send_dismissals() != 0) {
		k_work_schedule(&retry_work, K_SECONDS(1));
	}
}

static void retry_handler(struct k_work *work)
{
	send_removals();
}

static void remove_one(enum proto_evt type, uint32_t id, uint32_t revision)
{
	k_mutex_lock(&lock, K_FOREVER);
	if (pending_dismiss_count == PENDING_DISMISS_MAX) {
		memmove(&pending_dismiss[0], &pending_dismiss[1],
			sizeof(pending_dismiss) - sizeof(pending_dismiss[0]));
		pending_dismiss_count--;
	}
	pending_dismiss[pending_dismiss_count++] =
		(struct dismissal){.type = type, .id = id, .revision = revision};
	k_mutex_unlock(&lock);

	send_removals();
}

void link_dismiss(uint32_t id, uint32_t revision)
{
	remove_one(EVT_DISMISS, id, revision);
}

void link_hide(uint32_t id, uint32_t revision)
{
	remove_one(EVT_HIDE, id, revision);
}

/* Not kept for later when out of range: by then the phone may hold notifications
 * that the user has never seen.
 */
static int remove_all(enum proto_evt type)
{
	int err = send_plain(type);

	if (err == 0) {
		notif_store_clear();
		ui_post(UI_EVT_NOTIFS);
	}
	return err;
}

int link_dismiss_all(void)
{
	return remove_all(EVT_DISMISS_ALL);
}

int link_hide_all(void)
{
	return remove_all(EVT_HIDE_ALL);
}

int link_find_phone(bool on)
{
	struct proto_event evt;
	int err;

	proto_event_init(&evt, EVT_FIND_PHONE);
	proto_event_add(&evt, TAG_ON, on, 1);
	err = send(&evt);
	if (err == 0) {
		k_mutex_lock(&lock, K_FOREVER);
		state.finding_phone = on;
		k_mutex_unlock(&lock);
		ui_post(UI_EVT_PHONE);
	}
	return err;
}

void link_need_icon(uint32_t icon)
{
	struct proto_event evt;
	bool asked;

	k_mutex_lock(&lock, K_FOREVER);
	asked = icon_asked == icon;
	icon_asked = icon; /* before it is sent: the answer may come at once */
	k_mutex_unlock(&lock);
	if (asked) {
		return;
	}
	proto_event_init(&evt, EVT_ICON);
	proto_event_add(&evt, TAG_ICON, icon, 4);
	if (send(&evt) != 0) {
		k_mutex_lock(&lock, K_FOREVER);
		icon_asked = 0;
		k_mutex_unlock(&lock);
	}
}

int link_media_key(enum media_key key)
{
	struct proto_event evt;

	proto_event_init(&evt, EVT_MEDIA_KEY);
	proto_event_add(&evt, TAG_KEY, key, 1);
	return send(&evt);
}

int link_action(uint32_t id, uint8_t action)
{
	struct proto_event evt;

	proto_event_init(&evt, EVT_ACTION);
	proto_event_add(&evt, TAG_ID, id, 4);
	proto_event_add(&evt, TAG_INDEX, action, 1);
	return send_answer(&evt);
}

int link_reply(uint32_t id, uint8_t action, uint8_t reply)
{
	struct proto_event evt;

	proto_event_init(&evt, EVT_REPLY);
	proto_event_add(&evt, TAG_ID, id, 4);
	proto_event_add(&evt, TAG_INDEX, action, 1);
	proto_event_add(&evt, TAG_KEY, reply, 1);
	return send_answer(&evt);
}

int link_call_action(enum call_action action)
{
	struct proto_event evt;
	uint32_t id;
	int err;

	k_mutex_lock(&lock, K_FOREVER);
	id = state.call_id;
	k_mutex_unlock(&lock);

	proto_event_init(&evt, EVT_CALL_ACTION);
	proto_event_add(&evt, TAG_ID, id, 4);
	proto_event_add(&evt, TAG_KEY, action, 1);
	err = send(&evt);

	k_mutex_lock(&lock, K_FOREVER);
	if (err == 0 && state.call_id == id) {
		state.call_active = false;
	}
	k_mutex_unlock(&lock);
	ui_post(UI_EVT_CALL);
	return err;
}

void link_stop_find_watch(void)
{
	send_plain(EVT_WATCH_FOUND); /* the phone stops showing that it searches */

	k_mutex_lock(&lock, K_FOREVER);
	state.find_watch = false;
	k_mutex_unlock(&lock);
	ui_post(UI_EVT_FIND_WATCH);
}

void link_get_state(struct phone_state *out)
{
	k_mutex_lock(&lock, K_FOREVER);
	*out = state;
	k_mutex_unlock(&lock);
}

static int send_hello(void)
{
	struct proto_event evt;
	int level = battery_percent();

	proto_event_init(&evt, EVT_HELLO);
	proto_event_add(&evt, TAG_VERSION, PROTO_VERSION, 1);
	if (level >= 0) {
		proto_event_add(&evt, TAG_BATTERY, level, 1);
	}
	return send_tracked(&evt, 0);
}

uint32_t link_media_position(const struct phone_state *s)
{
	int64_t passed = (k_uptime_get() - s->media_time) * s->media_speed / 100;

	return MIN(s->media_position + passed, s->media_duration);
}

static void forget_live_state(void)
{
	/* Whatever was live on the phone is unknown from here on */
	state.battery_known = false;
	state.media_active = false;
	state.volume_known = false;
	state.call_active = false;
	state.find_watch = false;
	state.finding_phone = false;
}

int link_set_ready(bool ready)
{
	bool answer_lost = false;
	int err = 0;

	k_mutex_lock(&lock, K_FOREVER);
	state.ready = ready;
	if (!ready) {
		forget_live_state();
		icon_asked = 0;
		answer_lost = answer_token != 0;
		answer_token = 0;
		for (int i = 0; i < pending_dismiss_count; i++) {
			pending_dismiss[i].token = 0;
		}
	}
	k_mutex_unlock(&lock);
	if (answer_lost) {
		ui_post(UI_EVT_ANSWER_LOST);
	}

	if (ready) {
		/* Order matters: the phone starts a sync when it sees HELLO */
		err = send_dismissals();
		if (err == 0) {
			err = send_hello();
		}
	}

	ui_post(UI_EVT_LINK | UI_EVT_PHONE | UI_EVT_CALL | UI_EVT_FIND_WATCH);
	return err;
}

void link_forget(void)
{
	notif_store_clear();
	icons_clear();

	k_mutex_lock(&lock, K_FOREVER);
	pending_dismiss_count = 0;
	memset(&state, 0, sizeof(state));
	k_mutex_unlock(&lock);
	ui_post(UI_EVT_NOTIFS | UI_EVT_LINK | UI_EVT_PHONE | UI_EVT_CALL | UI_EVT_FIND_WATCH);
}

/* ---- Incoming ---------------------------------------------------------- */

#define COPY(field, tlv) proto_copy_text(field, sizeof(field), (tlv)->value, (tlv)->len)

static int on_notify(struct proto_iter *it)
{
	struct notification *n = &incoming;
	struct proto_tlv tlv;
	bool has_id = false;
	int ret;

	memset(n, 0, sizeof(*n));

	while ((ret = proto_iter_next(it, &tlv)) > 0) {
		switch (tlv.tag) {
		case TAG_ID:
			n->id = proto_tlv_uint(&tlv, 4, 0);
			has_id = tlv.len == 4;
			break;
		case TAG_TIME:
			n->time = proto_tlv_uint(&tlv, 4, 0);
			break;
		case TAG_REVISION:
			n->revision = proto_tlv_uint(&tlv, 4, 0);
			break;
		case TAG_CATEGORY:
			n->category = proto_tlv_uint(&tlv, 1, NOTIF_CAT_OTHER);
			if (n->category >= NOTIF_CAT_COUNT) {
				n->category = NOTIF_CAT_OTHER;
			}
			break;
		case TAG_FLAGS: {
			uint32_t flags = proto_tlv_uint(&tlv, 1, 0);

			n->priority = flags & NOTIFY_FLAG_PRIORITY;
			n->silent = flags & NOTIFY_FLAG_SILENT;
			break;
		}
		case TAG_ICON:
			n->icon = proto_tlv_uint(&tlv, 4, 0);
			break;
		case TAG_APP:
			COPY(n->app, &tlv);
			break;
		case TAG_TITLE:
			COPY(n->title, &tlv);
			break;
		case TAG_TEXT:
			COPY(n->text, &tlv);
			break;
		case TAG_ACTION:
			if (tlv.len > 1 && n->action_count < NOTIF_MAX_ACTIONS) {
				struct notif_action *a = &n->actions[n->action_count++];

				a->is_reply = tlv.value[0] & ACTION_FLAG_REPLY;
				proto_copy_text(a->title, sizeof(a->title), tlv.value + 1,
						tlv.len - 1);
			}
			break;
		default: /* newer phone app: ignore what we do not know */
			break;
		}
	}
	if (ret < 0) {
		return ret;
	}
	if (!has_id) {
		return -EINVAL;
	}
	if (n->time == 0) {
		n->time = timekeeping_now();
	}

	bool alert = notif_store_put(n) == NOTIF_ADDED && !n->silent;

	ui_post(UI_EVT_NOTIFS | (alert ? UI_EVT_ALERT : 0) |
		(alert && n->priority ? UI_EVT_ALERT_PRIORITY : 0));
	return 0;
}

static int on_time(struct proto_iter *it)
{
	struct proto_tlv tlv;
	uint32_t epoch = 0;
	int16_t tz = 0;
	int ret;

	while ((ret = proto_iter_next(it, &tlv)) > 0) {
		if (tlv.tag == TAG_TIME) {
			epoch = proto_tlv_uint(&tlv, 4, 0);
		} else if (tlv.tag == TAG_TZ) {
			tz = (int16_t)proto_tlv_uint(&tlv, 2, 0);
		}
	}
	if (ret < 0) {
		return ret;
	}
	if (epoch == 0) {
		return -EINVAL;
	}

	timekeeping_set(epoch, tz);
	ui_post(UI_EVT_PHONE);
	return 0;
}

/* Parses into a copy, so a malformed message leaves the state untouched */
static int on_state(uint8_t cmd, struct proto_iter *it)
{
	static struct phone_state next; /* transport thread only */
	struct proto_tlv tlv;
	uint32_t events = UI_EVT_PHONE;
	int ringing = -1; /* the phone may be found and silenced from its own screen */
	int ret;

	link_get_state(&next);

	switch (cmd) {
	case CMD_MEDIA:
		next.media_title[0] = '\0';
		next.media_artist[0] = '\0';
		next.media_playing = false;
		next.volume_known = false;
		next.media_duration = 0;
		next.media_position = 0;
		next.media_speed = 0;
		next.media_time = k_uptime_get();
		break;
	case CMD_CALL:
		next.call_name[0] = '\0';
		next.call_app[0] = '\0';
		next.call_active = false;
		events = UI_EVT_CALL;
		break;
	case CMD_REPLIES:
		next.reply_count = 0;
		break;
	case CMD_FIND_WATCH:
		next.find_watch = false;
		events = UI_EVT_FIND_WATCH;
		break;
	default:
		break;
	}

	while ((ret = proto_iter_next(it, &tlv)) > 0) {
		switch (tlv.tag) {
		case TAG_BATTERY:
			next.battery = MIN(proto_tlv_uint(&tlv, 1, 0), 100);
			next.battery_known = true;
			break;
		case TAG_CHARGING:
			next.charging = proto_tlv_uint(&tlv, 1, 0);
			break;
		case TAG_LANGUAGE:
			next.language = proto_tlv_uint(&tlv, 1, LANGUAGE_UNKNOWN);
			break;
		case TAG_TITLE:
			if (cmd == CMD_CALL) {
				COPY(next.call_name, &tlv);
			} else {
				COPY(next.media_title, &tlv);
			}
			break;
		case TAG_APP:
			COPY(next.call_app, &tlv);
			break;
		case TAG_ARTIST:
			COPY(next.media_artist, &tlv);
			break;
		case TAG_PLAYING:
			next.media_playing = proto_tlv_uint(&tlv, 1, 0);
			break;
		case TAG_POSITION:
			next.media_position = proto_tlv_uint(&tlv, 4, 0);
			break;
		case TAG_DURATION:
			next.media_duration = proto_tlv_uint(&tlv, 4, 0);
			break;
		case TAG_SPEED:
			next.media_speed = proto_tlv_uint(&tlv, 2, 0);
			break;
		case TAG_VOLUME:
			next.volume_known = tlv.len == 1;
			next.volume = MIN(proto_tlv_uint(&tlv, 1, 0), 100);
			break;
		case TAG_ID:
			next.call_id = proto_tlv_uint(&tlv, 4, 0);
			break;
		case TAG_ON:
			if (cmd == CMD_CALL) {
				next.call_active = proto_tlv_uint(&tlv, 1, 0);
			} else if (cmd == CMD_FIND_WATCH) {
				next.find_watch = proto_tlv_uint(&tlv, 1, 0);
			} else if (cmd == CMD_PHONE_STATUS) {
				ringing = proto_tlv_uint(&tlv, 1, 0);
			}
			break;
		case TAG_REPLY:
			if (next.reply_count < LINK_MAX_REPLIES) {
				COPY(next.replies[next.reply_count], &tlv);
				next.reply_count++;
			}
			break;
		default:
			break;
		}
	}
	if (ret < 0) {
		return ret;
	}

	if (cmd == CMD_MEDIA) {
		next.media_active = next.media_title[0] != '\0';
	}

	k_mutex_lock(&lock, K_FOREVER);
	/* Written by the UI thread, so it may have changed since the copy */
	next.finding_phone = ringing < 0 ? state.finding_phone : ringing;
	if (cmd != CMD_FIND_WATCH) {
		next.find_watch = state.find_watch;
	}
	if (cmd != CMD_CALL) {
		next.call_active = state.call_active;
	}
	state = next;
	k_mutex_unlock(&lock);
	ui_post(events);
	return 0;
}

static int on_remove(struct proto_iter *it)
{
	struct proto_tlv tlv;
	int ret;

	while ((ret = proto_iter_next(it, &tlv)) > 0) {
		if (tlv.tag == TAG_ID && tlv.len == 4) {
			notif_store_remove(proto_tlv_uint(&tlv, 4, 0));
		}
	}
	ui_post(UI_EVT_NOTIFS);
	return ret;
}

static int on_icon(struct proto_iter *it)
{
	const uint8_t *pixels = NULL;
	struct proto_tlv tlv;
	uint32_t icon = 0;
	int ret;

	while ((ret = proto_iter_next(it, &tlv)) > 0) {
		if (tlv.tag == TAG_ICON) {
			icon = proto_tlv_uint(&tlv, 4, 0);
		} else if (tlv.tag == TAG_PIXELS && tlv.len == ICON_BYTES) {
			pixels = tlv.value;
		}
	}
	if (ret < 0) {
		return ret;
	}
	if (icon == 0 || pixels == NULL) {
		return -EINVAL;
	}
	icons_put(icon, pixels);
	/* Once it is dropped for others it may be asked for again */
	k_mutex_lock(&lock, K_FOREVER);
	if (icon_asked == icon) {
		icon_asked = 0;
	}
	k_mutex_unlock(&lock);
	ui_post(UI_EVT_NOTIFS);
	return 0;
}

int link_receive(const uint8_t *frame, size_t len)
{
	struct proto_iter it;
	int ret = proto_reassembler_push(&reassembler, frame, len);

	if (ret <= 0) {
		if (ret < 0) {
			LOG_WRN("Bad frame (%d)", ret);
		}
		return ret;
	}

	uint8_t cmd = reassembler.buf[0];

	proto_iter_init(&it, reassembler.buf, ret);

	switch (cmd) {
	case CMD_NOTIFY:
		ret = on_notify(&it);
		break;
	case CMD_ICON:
		ret = on_icon(&it);
		break;
	case CMD_REMOVE:
		ret = on_remove(&it);
		break;
	case CMD_CLEAR:
		notif_store_clear();
		ui_post(UI_EVT_NOTIFS);
		ret = 0;
		break;
	case CMD_TIME:
		ret = on_time(&it);
		break;
	case CMD_SYNC_BEGIN:
		notif_store_sync_begin();
		ret = 0;
		break;
	case CMD_SYNC_END:
		notif_store_sync_end();
		/* Before it could read its notifications, the phone had no icons to send */
		k_mutex_lock(&lock, K_FOREVER);
		icon_asked = 0;
		k_mutex_unlock(&lock);
		ui_post(UI_EVT_NOTIFS);
		ret = 0;
		break;
	case CMD_FIND_WATCH:
	case CMD_PHONE_STATUS:
	case CMD_MEDIA:
	case CMD_CALL:
	case CMD_REPLIES:
		ret = on_state(cmd, &it);
		break;
	default:
		LOG_WRN("Unknown command 0x%02x", cmd);
		ret = -ENOTSUP;
		break;
	}

	if (ret < 0) {
		LOG_WRN("Command 0x%02x rejected (%d)", cmd, ret);
	}
	return ret;
}
