/*
 * One notification per page. Left/right browses, up removes it from the watch (once
 * the text is scrolled to its end), the bin deletes it on the phone too, both with an
 * undo. Down returns to the watch face.
 */
#include <stdio.h>
#include <string.h>

#include "notifications/icons.h"
#include "timekeeping/timekeeping.h"
#include "ui/ui_internal.h"

#define UNDO_MS 4000

static lv_obj_t *dot; /* in the color of the category, while there is no icon */
static lv_obj_t *icon;
static lv_obj_t *app;
static lv_obj_t *meta;
static lv_obj_t *title;
static lv_obj_t *scroller;
static lv_obj_t *body;
static lv_obj_t *empty;
static lv_obj_t *content; /* parent of everything shown when the list is not empty */
static lv_obj_t *btn_actions;

static struct notification shown; /* what is on the screen now */
static bool has_shown;
static bool pending_on_phone; /* or only on the watch */
static uint32_t pending_delete;
static bool has_pending;
static lv_timer_t *delete_timer;
static bool hint_waiting; /* for the undo to finish */

/* What the open menu acts on. Not `shown`: that may change under the menu. */
static struct notification target;
static bool has_target;
static uint8_t picked_action;

static lv_color_t category_color(const struct notification *n)
{
	static const uint32_t colors[NOTIF_CAT_COUNT] = {
		[NOTIF_CAT_OTHER] = 0x8e8e93,    [NOTIF_CAT_MESSAGE] = 0x34c759,
		[NOTIF_CAT_EMAIL] = 0xff453a,    [NOTIF_CAT_SOCIAL] = 0x9146ff,
		[NOTIF_CAT_CALENDAR] = 0x4c8dff, [NOTIF_CAT_CALL] = 0x30d158,
		[NOTIF_CAT_ALARM] = 0xff9f0a,
	};

	return lv_color_hex(colors[n->category]);
}

static void show_icon(uint32_t id)
{
	static uint8_t pixels[ICON_BYTES] __aligned(4);
	static const lv_image_dsc_t image = {
		.header = {
			.magic = LV_IMAGE_HEADER_MAGIC,
			.cf = LV_COLOR_FORMAT_RGB565,
			.w = ICON_SIZE,
			.h = ICON_SIZE,
			.stride = ICON_SIZE * 2,
		},
		.data_size = ICON_BYTES,
		.data = pixels,
	};
	static uint32_t drawn;
	bool here = id != 0 && (id == drawn || icons_get(id, pixels));

	if (here && id != drawn) {
		drawn = id;
		lv_image_set_src(icon, &image);
		lv_obj_invalidate(icon);
	}
	ui_set_visible(icon, here);
	ui_set_visible(dot, !here);
	/* So near the edge, a wider row would lose the corner of the icon */
	lv_obj_set_style_max_width(app, here ? 86 : 120, 0);
	if (id != 0 && !here) {
		link_need_icon(id);
	}
}

static void format_time(uint32_t when, char *out, size_t size)
{
	struct tm t;
	struct tm now;

	out[0] = '\0';
	if (!timekeeping_local(when, &t) || !timekeeping_local(timekeeping_now(), &now)) {
		return;
	}
	if (t.tm_yday == now.tm_yday && t.tm_year == now.tm_year) {
		snprintf(out, size, "%02d:%02d", t.tm_hour, t.tm_min);
	} else {
		snprintf(out, size, "%d/%d %02d:%02d", t.tm_mday, t.tm_mon + 1, t.tm_hour,
			 t.tm_min);
	}
}

static void show_index(int index)
{
	static struct notification n;
	char when[24];
	char text[64];
	int count = notif_store_count();

	has_shown = notif_store_get(index, &n);
	ui_set_visible(content, has_shown);
	ui_set_visible(empty, !has_shown);
	ui_set_text(empty, T("All clear", "אין התראות"));
	if (!has_shown) {
		return;
	}

	bool same = shown.id == n.id && strcmp(shown.title, n.title) == 0 &&
		    strcmp(shown.text, n.text) == 0;

	shown = n;
	lv_obj_set_style_bg_color(dot, category_color(&n), 0);
	show_icon(n.icon);
	ui_set_phone_text(app, n.app);
	ui_set_phone_text(title, n.title);
	ui_set_phone_text(body, n.text);
	ui_set_visible(body, n.text[0] != '\0');
	if (!same) {
		lv_obj_scroll_to_y(scroller, 0, LV_ANIM_OFF);
	}

	format_time(n.time, when, sizeof(when));
	snprintf(text, sizeof(text), "%s%s%d/%d", when, when[0] ? "  ·  " : "", index + 1, count);
	ui_set_text(meta, text);
	lv_obj_set_style_text_color(meta, n.priority ? C_YELLOW : C_MUTED, 0);

	ui_set_visible(btn_actions, n.action_count > 0 && phone.ready);

	/* An alert opens this page by itself. It is read only once somebody is there. */
	if (ui_current_page() == PAGE_NOTIFS && ui_user_present()) {
		notif_store_mark_read(n.id);
	}
}

/* The quick replies in the menu that is open */
static bool replies_open;
static int offered_count;
static char offered[LINK_MAX_REPLIES][sizeof(phone.replies[0])];

/* The user chose what to do with one notification, in the form it had */
static void check_target(void)
{
	static struct notification now;

	if (has_target && (!notif_store_get(notif_store_index_of(target.id), &now) ||
			   now.action_count != target.action_count ||
			   memcmp(now.actions, target.actions, sizeof(now.actions)) != 0)) {
		has_target = false;
		ui_menu_close();
	}
}

/* Only the place in the list is sent, and after a change it is of another reply */
void ui_notifs_check_replies(void)
{
	bool same = offered_count == phone.reply_count;

	if (!replies_open) {
		return;
	}
	for (int i = 0; same && i < offered_count; i++) {
		same = strcmp(offered[i], phone.replies[i]) == 0;
	}
	if (!same) {
		replies_open = false;
		has_target = false;
		ui_menu_close();
	}
}

void ui_notifs_refresh(void)
{
	check_target();

	/* Opened from the watch face it starts from the newest, whatever came meanwhile */
	int index = has_shown && ui_current_page() == PAGE_NOTIFS
			    ? notif_store_index_of(shown.id)
			    : 0;

	show_index(MAX(index, 0));
}

void ui_notifs_show_alert(void)
{
	static struct notification n;
	int index = 0;

	has_target = false;
	ui_menu_close();
	/* Not always the first: after a sync, silent ones may be newer */
	for (int i = 0; notif_store_get(i, &n); i++) {
		if (!n.read && !n.silent && (n.priority || !app_settings.dnd)) {
			index = i;
			break;
		}
	}
	show_index(index);
}

void ui_notifs_hint_new(void)
{
	if (has_pending) {
		hint_waiting = true; /* the undo is more urgent */
		return;
	}
	ui_toast(T("New notification", "התראה חדשה"), 2500, ui_notifs_show_alert);
}

static void step(int delta)
{
	int count = notif_store_count();
	int index = notif_store_index_of(shown.id);

	if (count > 0) {
		show_index((MAX(index, 0) + delta + count) % count);
	}
}

/* ---- Deleting ---------------------------------------------------------- */

static void commit_delete(void)
{
	if (delete_timer != NULL) {
		lv_timer_delete(delete_timer);
		delete_timer = NULL;
	}
	if (has_pending) {
		uint32_t revision;

		has_pending = false;
		/* A new message in the same chat brought it back: that one stays */
		if (notif_store_remove_hidden(pending_delete, &revision)) {
			(pending_on_phone ? link_dismiss : link_hide)(pending_delete, revision);
		}
	}
}

static void show_waiting_hint(void)
{
	if (hint_waiting) {
		hint_waiting = false;
		ui_notifs_hint_new();
	}
}

static void on_delete_timer(lv_timer_t *timer)
{
	commit_delete();
	show_waiting_hint();
}

bool ui_notifs_can_undo(void)
{
	return has_pending;
}

static void undo_delete(void)
{
	if (!has_pending) {
		return;
	}
	lv_timer_delete(delete_timer);
	delete_timer = NULL;
	has_pending = false;
	notif_store_set_hidden(pending_delete, false);
	show_index(MAX(notif_store_index_of(pending_delete), 0));
	show_waiting_hint();
}

static void remove_shown(bool on_phone)
{
	if (!has_shown) {
		return;
	}
	commit_delete(); /* only the last one can be undone */

	int index = notif_store_index_of(shown.id);

	if (index < 0) {
		return;
	}
	pending_delete = shown.id;
	pending_on_phone = on_phone;
	has_pending = true;
	notif_store_set_hidden(pending_delete, true);
	delete_timer = lv_timer_create(on_delete_timer, UNDO_MS, NULL);
	ui_toast(on_phone ? T("Deleted on both\nTap here to undo", "נמחק גם בטלפון\nהקש כאן לביטול")
			  : T("Removed from watch\nTap here to undo",
			      "הוסר מהשעון בלבד\nהקש כאן לביטול"),
		 UNDO_MS, undo_delete);

	show_index(MIN(index, MAX(notif_store_count() - 1, 0)));
}

void ui_notifs_leave(void)
{
	ui_toast_hide(); /* the undo and the hint belong to this page */
	commit_delete();
	hint_waiting = false;
	has_target = false;
	replies_open = false;
	has_shown = false; /* next time start from the newest */
	ui_menu_close();
}

/* ---- Actions ----------------------------------------------------------- */

static void on_reply_picked(int index)
{
	replies_open = false;
	int err = link_reply(target.id, picked_action, index);

	has_target = false;
	ui_toast(err ? T("Not sent", "לא נשלח") : T("Sending...", "שולח..."), 6000, NULL);
}

static void on_action_picked(int index)
{
	picked_action = index;

	if (target.actions[index].is_reply) {
		const char *titles[LINK_MAX_REPLIES];

		if (phone.reply_count == 0) {
			has_target = false;
			ui_toast(T("No quick replies", "אין תשובות מהירות"), 1500, NULL);
			return;
		}
		for (int i = 0; i < phone.reply_count; i++) {
			titles[i] = phone.replies[i];
			strcpy(offered[i], phone.replies[i]);
		}
		offered_count = phone.reply_count;
		replies_open = true;
		ui_menu_open(titles, phone.reply_count, on_reply_picked);
		return;
	}
	int err = link_action(target.id, index);

	has_target = false;
	ui_toast(err ? T("Not sent", "לא נשלח") : T("Sending...", "שולח..."), 6000, NULL);
}

static void on_actions(lv_event_t *e)
{
	const char *titles[NOTIF_MAX_ACTIONS];

	target = shown;
	has_target = true;
	replies_open = false;
	for (int i = 0; i < target.action_count; i++) {
		titles[i] = target.actions[i].title;
	}
	ui_menu_open(titles, target.action_count, on_action_picked);
}

static void on_delete(lv_event_t *e)
{
	remove_shown(true);
}

static void on_delete_all_picked(int index)
{
	if (index > 1) {
		return;
	}
	/* First the one that waits for its undo: it may be of the other kind */
	commit_delete();
	if ((index == 0 ? link_dismiss_all() : link_hide_all()) != 0) {
		ui_toast(T("Phone not connected", "הטלפון לא מחובר"), 1500, NULL);
	}
}

static void on_delete_long(lv_event_t *e)
{
	const char *choices[] = {T("Delete all", "מחק הכול"),
				 T("Clear the watch", "נקה את השעון"), T("Cancel", "ביטול")};

	lv_indev_wait_release(lv_indev_active()); /* or it is also a click */
	has_target = false;
	replies_open = false;
	ui_menu_open(choices, ARRAY_SIZE(choices), on_delete_all_picked);
}

static void on_gesture(lv_event_t *e)
{
	switch (ui_gesture()) {
	case LV_DIR_LEFT:
		step(1);
		break;
	case LV_DIR_RIGHT:
		step(-1);
		break;
	case LV_DIR_TOP:
		remove_shown(false);
		break;
	case LV_DIR_BOTTOM:
		ui_go(PAGE_FACE);
		break;
	default:
		break;
	}
}

/* LVGL takes a swipe as a scroll even where no text is left in its direction, and the
 * page would never see it. So only the directions that have text are open to a scroll. */
static void on_scroller_touch(lv_event_t *e)
{
	lv_dir_t dir = LV_DIR_VER; /* once it scrolls, the finger may also go back */

	if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
		dir = (lv_obj_get_scroll_top(scroller) > 0 ? LV_DIR_TOP : LV_DIR_NONE) |
		      (lv_obj_get_scroll_bottom(scroller) > 0 ? LV_DIR_BOTTOM : LV_DIR_NONE);
	}
	lv_obj_set_scroll_dir(scroller, dir);
}

static void on_loaded(lv_event_t *e)
{
	ui_notifs_refresh();
}

lv_obj_t *ui_notifs_create(void)
{
	lv_obj_t *page = ui_page_create();
	lv_obj_t *header;
	lv_obj_t *buttons;
	lv_obj_t *button;

	lv_obj_add_event_cb(page, on_gesture, LV_EVENT_GESTURE, NULL);
	lv_obj_add_event_cb(page, on_loaded, LV_EVENT_SCREEN_LOAD_START, NULL);

	empty = ui_label(page, &font_title, C_MUTED);
	lv_obj_center(empty);

	content = lv_obj_create(page);
	lv_obj_remove_style_all(content);
	lv_obj_set_size(content, UI_SIZE, UI_SIZE);
	lv_obj_set_scrollable(content, false);
	lv_obj_set_gesture_bubble(content, true);

	header = lv_obj_create(content);
	lv_obj_remove_style_all(header);
	lv_obj_set_size(header, 140, 20);
	lv_obj_align(header, LV_ALIGN_TOP_MID, 0, 14);
	lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(header, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(header, 6, 0);

	dot = lv_obj_create(header);
	lv_obj_remove_style_all(dot);
	lv_obj_set_size(dot, 10, 10);
	lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
	icon = lv_image_create(header);
	app = ui_label(header, &font_small, C_TEXT);
	lv_obj_set_height(app, 18);
	lv_label_set_long_mode(app, LV_LABEL_LONG_MODE_DOTS);

	meta = ui_label(content, &font_small, C_MUTED);
	lv_obj_align(meta, LV_ALIGN_TOP_MID, 0, 34);

	scroller = lv_obj_create(content);
	lv_obj_remove_style_all(scroller);
	lv_obj_set_size(scroller, 208, 134);
	lv_obj_align(scroller, LV_ALIGN_TOP_MID, 0, 54);
	lv_obj_set_flex_flow(scroller, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(scroller, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER);
	lv_obj_add_event_cb(scroller, on_scroller_touch, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(scroller, on_scroller_touch, LV_EVENT_SCROLL_BEGIN, NULL);
	lv_obj_set_scroll_elastic(scroller, false);
	lv_obj_set_gesture_bubble(scroller, true);
	/* Scrolls with the text: some apps put all they have to say in the title */
	title = ui_text_label(scroller, &font_title, C_TEXT, 190);
	body = ui_text_label(scroller, &font_body, lv_color_hex(0xe0e0e0), 200);

	buttons = lv_obj_create(content);
	lv_obj_remove_style_all(buttons);
	lv_obj_set_size(buttons, 130, 40);
	lv_obj_align(buttons, LV_ALIGN_BOTTOM_MID, 0, -12);
	lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(buttons, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER);
	btn_actions = ui_round_button(buttons, LV_SYMBOL_LIST, 38, C_ACCENT, on_actions, NULL);
	button = ui_round_button(buttons, LV_SYMBOL_TRASH, 38, C_CARD, on_delete, NULL);
	lv_obj_add_event_cb(button, on_delete_long, LV_EVENT_LONG_PRESSED, NULL);

	return page;
}
