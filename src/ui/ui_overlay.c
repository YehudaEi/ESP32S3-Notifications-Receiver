/* What is drawn above every page: pairing code, incoming call, find watch, menu, toast */
#include <stdio.h>

#include "bluetooth/bluetooth.h"
#include "ui/ui_internal.h"

static lv_obj_t *pairing;
static lv_obj_t *pairing_code;
static lv_obj_t *pairing_label;
static lv_obj_t *call;
static lv_obj_t *call_name;
static lv_obj_t *call_app;
static bool call_failed;
static lv_obj_t *find;
static lv_obj_t *find_label;
static lv_obj_t *menu;
static void (*menu_pick)(int index);
static lv_obj_t *toast;
static lv_obj_t *toast_label;
static lv_timer_t *toast_timer;
static void (*toast_tap)(void);

/* A swipe over an overlay does nothing, and above all does not press its buttons */
static void on_swallow_gesture(lv_event_t *e)
{
	ui_gesture();
}

static lv_obj_t *overlay(lv_color_t color)
{
	lv_obj_t *o = lv_obj_create(lv_layer_top());

	lv_obj_remove_style_all(o);
	lv_obj_set_size(o, UI_SIZE, UI_SIZE);
	lv_obj_set_style_bg_color(o, color, 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(o, false);
	lv_obj_set_clickable(o, true); /* swallow touches */
	lv_obj_set_gesture_bubble(o, false);
	ui_set_visible(o, false);
	return o;
}

/* ---- Call -------------------------------------------------------------- */

static void on_call_button(lv_event_t *e)
{
	if (link_call_action((enum call_action)(uintptr_t)lv_event_get_user_data(e)) != 0) {
		call_failed = true; /* the call stays, and a toast would be under it */
	}
}

static void create_call(void)
{
	lv_obj_t *label;
	lv_obj_t *b;

	call = overlay(lv_color_hex(0x0b1a10));
	lv_obj_add_event_cb(call, on_swallow_gesture, LV_EVENT_GESTURE, NULL);
	label = ui_label(call, &lv_font_montserrat_28, C_GREEN);
	lv_label_set_text(label, LV_SYMBOL_CALL);
	lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 24);

	call_name = ui_text_label(call, &font_title, C_TEXT, 200);
	lv_obj_set_height(call_name, 56);
	lv_label_set_long_mode(call_name, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_align(call_name, LV_ALIGN_TOP_MID, 0, 64);
	call_app = ui_text_label(call, &font_small, C_MUTED, 180);
	lv_obj_align(call_app, LV_ALIGN_TOP_MID, 0, 122);

	b = ui_round_button(call, LV_SYMBOL_CLOSE, 54, C_RED, on_call_button,
			    (void *)CALL_DECLINE);
	lv_obj_align(b, LV_ALIGN_CENTER, -62, 54);
	b = ui_round_button(call, LV_SYMBOL_MUTE, 44, C_CARD, on_call_button, (void *)CALL_SILENCE);
	lv_obj_align(b, LV_ALIGN_CENTER, 0, 78);
	b = ui_round_button(call, LV_SYMBOL_CALL, 54, C_GREEN, on_call_button, (void *)CALL_ANSWER);
	lv_obj_align(b, LV_ALIGN_CENTER, 62, 54);
}

/* ---- Find watch -------------------------------------------------------- */

static void on_find_tap(lv_event_t *e)
{
	link_stop_find_watch();
}

static void on_find_blink(lv_timer_t *timer)
{
	static bool on;

	if (phone.find_watch) {
		on = !on;
		lv_obj_set_style_bg_color(find, on ? C_TEXT : C_ACCENT, 0);
	}
}

static void create_find(void)
{
	find = overlay(C_ACCENT);
	find_label = ui_label(find, &font_title, lv_color_hex(0x000000));
	lv_obj_center(find_label);
	lv_obj_add_event_cb(find, on_find_tap, LV_EVENT_CLICKED, NULL);
	lv_timer_create(on_find_blink, 400, NULL);
}

/* ---- Pairing ----------------------------------------------------------- */

static void create_pairing(void)
{
	lv_obj_t *label;

	pairing = overlay(C_BG);
	pairing_label = ui_label(pairing, &font_body, C_MUTED);
	lv_obj_align(pairing_label, LV_ALIGN_CENTER, 0, -50);
	pairing_code = ui_label(pairing, &lv_font_montserrat_46, C_TEXT);
	lv_obj_center(pairing_code);
	label = ui_label(pairing, &lv_font_montserrat_28, C_ACCENT);
	lv_label_set_text(label, LV_SYMBOL_BLUETOOTH);
	lv_obj_align(label, LV_ALIGN_CENTER, 0, 62);
}

/* ---- Menu -------------------------------------------------------------- */

static void on_menu_item(lv_event_t *e)
{
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	void (*pick)(int) = menu_pick;

	/* Closed first: the callback may open the next menu */
	ui_menu_close();
	if (pick != NULL) {
		pick(index);
	}
}

static void on_menu_gesture(lv_event_t *e)
{
	lv_dir_t dir = ui_gesture();

	if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) {
		ui_menu_close();
	}
}

void ui_menu_open(const char *const *titles, int count, void (*on_pick)(int index))
{
	ui_menu_close();
	menu_pick = on_pick;

	menu = overlay(C_BG);
	lv_obj_set_scrollable(menu, true);
	lv_obj_set_scroll_dir(menu, LV_DIR_VER);
	lv_obj_set_flex_flow(menu, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(menu, count <= 3 ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START,
			      LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(menu, 8, 0);
	/* Room to bring the first and last items to the wide part of the circle */
	lv_obj_set_style_pad_ver(menu, count <= 3 ? 0 : 50, 0);
	lv_obj_add_event_cb(menu, on_menu_gesture, LV_EVENT_GESTURE, NULL);

	for (int i = 0; i < count; i++) {
		lv_obj_t *button = lv_button_create(menu);
		lv_obj_t *label = ui_text_label(button, &font_body, C_TEXT, 150);

		lv_obj_set_size(button, 180, 44);
		lv_obj_set_style_radius(button, 22, 0);
		lv_obj_set_style_bg_color(button, C_CARD, 0);
		lv_obj_set_style_shadow_width(button, 0, 0);
		lv_obj_set_height(label, 24);
		lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
		ui_set_phone_text(label, titles[i]);
		lv_obj_center(label);
		lv_obj_add_event_cb(button, on_menu_item, LV_EVENT_CLICKED, (void *)(intptr_t)i);
	}

	ui_set_visible(menu, true);
	/* A call or a pairing code still goes above the menu */
	lv_obj_move_to_index(menu, 0);
}

void ui_menu_close(void)
{
	if (menu != NULL) {
		/* Async: this may run inside an event of one of its buttons */
		ui_set_visible(menu, false);
		lv_obj_delete_async(menu);
		menu = NULL;
		menu_pick = NULL;
	}
}

/* ---- Toast ------------------------------------------------------------- */

static void on_toast_timer(lv_timer_t *timer)
{
	ui_toast_hide();
}

static void on_toast_tap(lv_event_t *e)
{
	void (*tap)(void) = toast_tap;

	ui_toast_hide();
	if (tap != NULL) {
		tap();
	}
}

void ui_toast(const char *text, uint32_t ms, void (*on_tap)(void))
{
	toast_tap = on_tap;
	lv_label_set_text(toast_label, text);
	ui_set_visible(toast, true);
	lv_timer_set_period(toast_timer, ms);
	lv_timer_reset(toast_timer);
	lv_timer_resume(toast_timer);
}

void ui_toast_hide(void)
{
	lv_timer_pause(toast_timer);
	ui_set_visible(toast, false);
	toast_tap = NULL;
}

/* The toast covers part of the page, and must not block swiping there */
static void on_toast_gesture(lv_event_t *e)
{
	ui_toast_hide();
	lv_obj_send_event(menu != NULL ? menu : lv_screen_active(), LV_EVENT_GESTURE, NULL);
}

static void create_toast(void)
{
	toast = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(toast);
	lv_obj_set_size(toast, 168, 46);
	lv_obj_align(toast, LV_ALIGN_BOTTOM_MID, 0, -26);
	lv_obj_set_style_radius(toast, 23, 0);
	lv_obj_set_style_bg_color(toast, lv_color_hex(0x3a3f47), 0);
	lv_obj_set_style_bg_opa(toast, LV_OPA_COVER, 0);
	lv_obj_set_clickable(toast, true);
	lv_obj_set_ext_click_area(toast, 10);
	lv_obj_add_event_cb(toast, on_toast_tap, LV_EVENT_CLICKED, NULL);
	lv_obj_set_gesture_bubble(toast, false);
	lv_obj_add_event_cb(toast, on_toast_gesture, LV_EVENT_GESTURE, NULL);
	toast_label = ui_label(toast, &font_small, C_TEXT);
	lv_obj_set_style_text_align(toast_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_center(toast_label);
	toast_timer = lv_timer_create(on_toast_timer, 1000, NULL);
	ui_toast_hide();
}

/* ------------------------------------------------------------------------ */

void ui_overlay_create(void)
{
	/* Later is higher */
	create_toast();
	create_find();
	create_call();
	create_pairing();
}

bool ui_overlay_active(void)
{
	return phone.call_active || phone.find_watch || bluetooth_passkey() >= 0;
}

void ui_overlay_refresh(void)
{
	int passkey = bluetooth_passkey();
	char text[16];

	if (passkey >= 0) {
		snprintf(text, sizeof(text), "%06d", passkey);
		ui_set_text(pairing_code, text);
	}
	ui_set_text(pairing_label, T("Type on the phone", "הקלד בטלפון"));
	ui_set_visible(pairing, passkey >= 0);

	ui_set_phone_text(call_name, phone.call_name);
	call_failed = call_failed && phone.call_active;
	ui_set_phone_text(call_app, call_failed ? T("Not sent", "לא נשלח") : phone.call_app);
	lv_obj_set_style_text_color(call_app, call_failed ? C_YELLOW : C_MUTED, 0);
	ui_set_visible(call, phone.call_active);

	ui_set_text(find_label, T("I'm here!", "אני כאן!"));
	ui_set_visible(find, phone.find_watch);
}
