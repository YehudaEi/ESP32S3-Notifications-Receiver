/*
 * One notification per page. Left/right browses, up deletes (once the text is
 * scrolled to its end) with an undo, down returns to the watch face.
 */
#include <stdio.h>
#include <string.h>

#include "timekeeping/timekeeping.h"
#include "ui/ui_internal.h"

#define UNDO_MS 4000

static lv_obj_t *dot;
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
static uint32_t pending_delete;
static bool has_pending;
static lv_timer_t *delete_timer;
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
	if (!has_shown) {
		return;
	}

	bool same = shown.id == n.id && strcmp(shown.text, n.text) == 0;

	shown = n;
	lv_obj_set_style_bg_color(dot, category_color(&n), 0);
	ui_set_phone_text(app, n.app);
	ui_set_phone_text(title, n.title);
	ui_set_phone_text(body, n.text);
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

void ui_notifs_refresh(void)
{
	int index = has_shown ? notif_store_index_of(shown.id) : 0;

	show_index(MAX(index, 0));
}

void ui_notifs_show_latest(void)
{
	show_index(0);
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
		has_pending = false;
		link_dismiss(pending_delete);
	}
}

static void on_delete_timer(lv_timer_t *timer)
{
	commit_delete();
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
}

static void delete_shown(void)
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
	has_pending = true;
	notif_store_set_hidden(pending_delete, true);
	delete_timer = lv_timer_create(on_delete_timer, UNDO_MS, NULL);
	ui_toast("Deleted. Tap to undo", UNDO_MS, undo_delete);

	show_index(MIN(index, MAX(notif_store_count() - 1, 0)));
}

void ui_notifs_leave(void)
{
	if (has_pending) {
		ui_toast_hide();
	}
	commit_delete();
	has_shown = false; /* next time start from the newest */
	ui_menu_close();
}

/* ---- Actions ----------------------------------------------------------- */

static void on_reply_picked(int index)
{
	link_reply(shown.id, picked_action, index);
	ui_toast("Reply sent", 1500, NULL);
}

static void on_action_picked(int index)
{
	picked_action = index;

	if (shown.actions[index].is_reply && phone.reply_count > 0) {
		const char *titles[LINK_MAX_REPLIES];

		for (int i = 0; i < phone.reply_count; i++) {
			titles[i] = phone.replies[i];
		}
		ui_menu_open(titles, phone.reply_count, on_reply_picked);
		return;
	}
	link_action(shown.id, index);
	ui_toast("Sent to phone", 1500, NULL);
}

static void on_actions(lv_event_t *e)
{
	const char *titles[NOTIF_MAX_ACTIONS];

	for (int i = 0; i < shown.action_count; i++) {
		titles[i] = shown.actions[i].title;
	}
	ui_menu_open(titles, shown.action_count, on_action_picked);
}

static void on_delete(lv_event_t *e)
{
	delete_shown();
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
		delete_shown();
		break;
	case LV_DIR_BOTTOM:
		ui_go(PAGE_FACE);
		break;
	default:
		break;
	}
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

	lv_obj_add_event_cb(page, on_gesture, LV_EVENT_GESTURE, NULL);
	lv_obj_add_event_cb(page, on_loaded, LV_EVENT_SCREEN_LOAD_START, NULL);

	empty = ui_label(page, &font_title, C_MUTED);
	lv_label_set_text(empty, "All clear");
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
	app = ui_label(header, &font_small, C_TEXT);
	lv_obj_set_style_max_width(app, 120, 0);
	lv_obj_set_height(app, 18);
	lv_label_set_long_mode(app, LV_LABEL_LONG_MODE_DOTS);

	meta = ui_label(content, &font_small, C_MUTED);
	lv_obj_align(meta, LV_ALIGN_TOP_MID, 0, 34);

	title = ui_text_label(content, &font_title, C_TEXT, 190);
	lv_obj_set_height(title, 28);
	lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 54);

	scroller = lv_obj_create(content);
	lv_obj_remove_style_all(scroller);
	lv_obj_set_size(scroller, 208, 104);
	lv_obj_align(scroller, LV_ALIGN_TOP_MID, 0, 84);
	lv_obj_set_scroll_dir(scroller, LV_DIR_VER);
	/* Not elastic: at the end of the text a swipe is a gesture, not a scroll */
	lv_obj_set_scroll_elastic(scroller, false);
	lv_obj_set_gesture_bubble(scroller, true);
	body = ui_text_label(scroller, &font_body, lv_color_hex(0xe0e0e0), 200);
	lv_obj_align(body, LV_ALIGN_TOP_MID, 0, 0);

	buttons = lv_obj_create(content);
	lv_obj_remove_style_all(buttons);
	lv_obj_set_size(buttons, 130, 40);
	lv_obj_align(buttons, LV_ALIGN_BOTTOM_MID, 0, -12);
	lv_obj_set_flex_flow(buttons, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(buttons, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER);
	btn_actions = ui_round_button(buttons, LV_SYMBOL_LIST, 38, C_ACCENT, on_actions, NULL);
	ui_round_button(buttons, LV_SYMBOL_TRASH, 38, C_CARD, on_delete, NULL);

	return page;
}
