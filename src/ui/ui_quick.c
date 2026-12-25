/* Quick settings, opened by swiping down on the watch face */
#include <stdio.h>
#include <zephyr/sys/util.h>

#include <zephyr/app_version.h>

#include "bluetooth/bluetooth.h"
#include "display/display.h"
#include "settings/app_settings.h"
#include "ui/ui_internal.h"

static lv_obj_t *info;
static lv_obj_t *slider;
static lv_obj_t *btn_dnd;
static lv_obj_t *btn_find;
static lv_obj_t *btn_motion;
static lv_obj_t *timeout_label;

static const uint16_t timeouts[] = {10, 15, 30, 60, 0};

static void on_gesture(lv_event_t *e)
{
	if (ui_gesture() == LV_DIR_TOP) {
		ui_go(PAGE_FACE);
	}
}

static void on_slider(lv_event_t *e)
{
	app_settings.brightness = lv_slider_get_value(slider);
	display_set_backlight(app_settings.brightness);
	if (lv_event_get_code(e) == LV_EVENT_RELEASED) {
		app_settings_save();
	}
}

static void on_dnd(lv_event_t *e)
{
	app_settings.dnd = !app_settings.dnd;
	app_settings_save();
	ui_quick_refresh();
	ui_toast(app_settings.dnd ? T("Do not disturb: on", "נא לא להפריע: פעיל")
				  : T("Do not disturb: off", "נא לא להפריע: כבוי"),
		 1500, NULL);
}

static void on_motion(lv_event_t *e)
{
	app_settings.wake_on_motion = !app_settings.wake_on_motion;
	app_settings_save();
	ui_quick_refresh();
	ui_toast(app_settings.wake_on_motion ? T("Wake on motion: on", "הדלקה בתנועה: פעיל")
					     : T("Wake on motion: off", "הדלקה בתנועה: כבוי"),
		 1500, NULL);
}

static void on_find(lv_event_t *e)
{
	if (!phone.ready) {
		ui_toast(T("Phone not connected", "הטלפון לא מחובר"), 1500, NULL);
		return;
	}
	bool start = !phone.finding_phone; /* `phone` changes only at the next refresh */

	if (link_find_phone(start) != 0) {
		ui_toast(T("Not sent", "לא נשלח"), 1500, NULL);
	} else if (start) {
		ui_toast(T("Find phone", "מצא את הטלפון"), 1500, NULL);
	}
}

static void on_timeout(lv_event_t *e)
{
	size_t i = 0;

	while (i < ARRAY_SIZE(timeouts) && timeouts[i] != app_settings.screen_timeout) {
		i++;
	}
	app_settings.screen_timeout = timeouts[(i + 1) % ARRAY_SIZE(timeouts)];
	app_settings_save();
	ui_quick_refresh();
}

static void on_forget_picked(int index)
{
	if (index == 0) {
		bluetooth_forget_phone();
		ui_toast(T("Phone forgotten", "הטלפון נשכח"), 2000, NULL);
	}
}

static void on_forget(lv_event_t *e)
{
	const char *choices[] = {T("Forget phone", "שכח טלפון"), T("Cancel", "ביטול")};

	if (!bluetooth_is_paired()) {
		ui_toast(T("No phone paired", "לא מוצמד טלפון"), 1500, NULL);
		return;
	}
	ui_menu_open(choices, ARRAY_SIZE(choices), on_forget_picked);
}

static lv_obj_t *row(lv_obj_t *parent, int y, int width)
{
	lv_obj_t *r = lv_obj_create(parent);

	lv_obj_remove_style_all(r);
	lv_obj_set_size(r, width, 48);
	lv_obj_align(r, LV_ALIGN_TOP_MID, 0, y);
	lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER);
	return r;
}

lv_obj_t *ui_quick_create(void)
{
	lv_obj_t *page = ui_page_create();
	lv_obj_t *r;
	lv_obj_t *button;

	lv_obj_add_event_cb(page, on_gesture, LV_EVENT_GESTURE, NULL);

	info = ui_label(page, &font_small, C_MUTED);
	lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(info, LV_ALIGN_TOP_MID, 0, 16);

	r = row(page, 58, 200);
	btn_dnd = ui_round_button(r, UI_SYMBOL_DND, 46, C_CARD, on_dnd, NULL);
	btn_find = ui_round_button(r, LV_SYMBOL_BELL, 46, C_CARD, on_find, NULL);
	btn_motion = ui_round_button(r, LV_SYMBOL_EYE_OPEN, 46, C_CARD, on_motion, NULL);

	slider = lv_slider_create(page);
	lv_obj_set_size(slider, 160, 16);
	lv_obj_align(slider, LV_ALIGN_TOP_MID, 0, 128);
	lv_obj_set_ext_click_area(slider, 10);
	lv_slider_set_range(slider, 5, 100);
	lv_slider_set_value(slider, app_settings.brightness, LV_ANIM_OFF);
	/* A drag on the slider is not a swipe on the page */
	lv_obj_set_gesture_bubble(slider, false);
	lv_obj_add_event_cb(slider, on_slider, LV_EVENT_VALUE_CHANGED, NULL);
	lv_obj_add_event_cb(slider, on_slider, LV_EVENT_RELEASED, NULL);

	r = row(page, 162, 150);
	button = ui_round_button(r, "", 46, C_CARD, on_timeout, NULL);
	timeout_label = lv_obj_get_child(button, 0);
	lv_obj_set_style_text_font(timeout_label, &font_small, 0);
	ui_round_button(r, LV_SYMBOL_BLUETOOTH, 46, C_CARD, on_forget, NULL);

	return page;
}

void ui_quick_refresh(void)
{
	char text[48];

	snprintf(text, sizeof(text), "%s\nv%s",
		 bluetooth_signal_weak() ? T("Weak signal", "קליטה חלשה")
		 : phone.ready           ? T("Phone connected", "הטלפון מחובר")
		 : bluetooth_is_paired() ? T("Phone away", "הטלפון רחוק")
					 : T("Not paired", "לא מוצמד"),
		 APP_VERSION_STRING);
	ui_set_text(info, text);

	lv_obj_set_style_bg_color(btn_dnd, app_settings.dnd ? C_RED : C_CARD, 0);
	lv_obj_set_style_bg_color(btn_find, phone.finding_phone ? C_YELLOW : C_CARD, 0);
	lv_obj_set_style_bg_color(btn_motion, app_settings.wake_on_motion ? C_ACCENT : C_CARD, 0);

	if (app_settings.screen_timeout == 0) {
		ui_set_text(timeout_label, T("On", "תמיד"));
	} else {
		snprintf(text, sizeof(text), T("%us", "%u שנ'"), app_settings.screen_timeout);
		ui_set_phone_text(timeout_label, text);
	}
}
