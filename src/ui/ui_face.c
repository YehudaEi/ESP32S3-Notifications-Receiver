/* Watch face: time, date, connection, batteries and the unread count */
#include <stdio.h>

#include "battery/battery.h"
#include "bluetooth/bluetooth.h"
#include "settings/app_settings.h"
#include "timekeeping/timekeeping.h"
#include "ui/ui_internal.h"

static lv_obj_t *status;
static lv_obj_t *silent;
static lv_obj_t *weak;
static lv_obj_t *waiting;
static lv_obj_t *waiting_count;
static lv_obj_t *clock_label;
static lv_obj_t *seconds;
static lv_obj_t *date;
static lv_obj_t *batteries;
static lv_obj_t *pill;
static lv_obj_t *pill_label;
static lv_obj_t *arc;

static const char *const hebrew_days[] = {"ראשון", "שני",   "שלישי", "רביעי",
					  "חמישי", "שישי", "שבת"};
static const char *const hebrew_months[] = {"ינואר", "פברואר", "מרץ",    "אפריל",
					    "מאי",   "יוני",   "יולי",   "אוגוסט",
					    "ספטמבר", "אוקטובר", "נובמבר", "דצמבר"};

static void on_gesture(lv_event_t *e)
{
	switch (ui_gesture()) {
	case LV_DIR_TOP:
		ui_go(PAGE_NOTIFS);
		break;
	case LV_DIR_BOTTOM:
		ui_go(PAGE_QUICK);
		break;
	case LV_DIR_LEFT:
		ui_go(PAGE_MEDIA);
		break;
	default:
		break;
	}
}

static void on_pill(lv_event_t *e)
{
	ui_go(PAGE_NOTIFS);
}

lv_obj_t *ui_face_create(void)
{
	lv_obj_t *page = ui_page_create();
	lv_obj_t *top;

	lv_obj_add_event_cb(page, on_gesture, LV_EVENT_GESTURE, NULL);

	/* The rim shows the watch battery */
	arc = lv_arc_create(page);
	lv_obj_set_size(arc, UI_SIZE - 6, UI_SIZE - 6);
	lv_obj_center(arc);
	lv_arc_set_rotation(arc, 270);
	lv_arc_set_bg_angles(arc, 0, 360);
	lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
	lv_obj_set_clickable(arc, false);
	lv_obj_set_style_arc_width(arc, 4, LV_PART_MAIN);
	lv_obj_set_style_arc_width(arc, 4, LV_PART_INDICATOR);
	lv_obj_set_style_arc_color(arc, C_CARD, LV_PART_MAIN);

	top = lv_obj_create(page);
	lv_obj_remove_style_all(top);
	lv_obj_set_size(top, 144, 24);
	lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 23);
	lv_obj_set_clickable(top, false);
	lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(top, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER,
			      LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(top, 8, 0);

	weak = ui_label(top, &lv_font_montserrat_20, C_YELLOW);
	lv_label_set_text(weak, LV_SYMBOL_WARNING);
	status = ui_label(top, &lv_font_montserrat_20, C_MUTED);
	lv_label_set_text(status, LV_SYMBOL_BLUETOOTH);
	waiting = ui_label(top, &lv_font_montserrat_20, C_MUTED);
	lv_label_set_text(waiting, LV_SYMBOL_BELL);
	waiting_count = ui_label(top, &font_body, C_MUTED);
	silent = ui_label(top, &font_moon, C_RED);
	lv_label_set_text(silent, UI_SYMBOL_DND);

	clock_label = ui_label(page, &font_clock, C_TEXT);
	lv_obj_align(clock_label, LV_ALIGN_CENTER, 0, -22);

	seconds = ui_label(page, &font_body, C_MUTED);

	date = ui_label(page, &font_body, C_MUTED);
	lv_obj_align(date, LV_ALIGN_CENTER, 0, 24);

	pill = lv_button_create(page);
	lv_obj_set_size(pill, LV_SIZE_CONTENT, 34);
	lv_obj_set_style_radius(pill, 17, 0);
	lv_obj_set_style_pad_hor(pill, 16, 0);
	lv_obj_set_style_pad_ver(pill, 0, 0);
	lv_obj_set_style_shadow_width(pill, 0, 0);
	lv_obj_align(pill, LV_ALIGN_CENTER, 0, 58);
	lv_obj_add_event_cb(pill, on_pill, LV_EVENT_CLICKED, NULL);
	pill_label = ui_label(pill, &font_body, C_TEXT);
	lv_obj_center(pill_label);

	batteries = ui_label(page, &lv_font_montserrat_14, C_MUTED);
	lv_obj_align(batteries, LV_ALIGN_BOTTOM_MID, 0, -20);

	return page;
}

static const char *battery_symbol(int pct)
{
	return pct > 85   ? LV_SYMBOL_BATTERY_FULL
	       : pct > 60 ? LV_SYMBOL_BATTERY_3
	       : pct > 35 ? LV_SYMBOL_BATTERY_2
	       : pct > 12 ? LV_SYMBOL_BATTERY_1
			  : LV_SYMBOL_BATTERY_EMPTY;
}

static void refresh_status(void)
{
	enum bt_state s = bluetooth_state();
	bool ready = phone.ready;

	ui_set_visible(silent, app_settings.dnd);
	ui_set_visible(weak, bluetooth_signal_weak());
	lv_obj_set_style_text_color(status,
				    bluetooth_signal_weak()     ? C_YELLOW
				    : ready                     ? C_ACCENT
				    : s == BT_STATE_CONNECTED   ? C_YELLOW
				    : s == BT_STATE_ADVERTISING ? C_MUTED
								: C_RED,
				    0);
}

static void refresh_batteries(void)
{
	char text[48] = "";
	int watch = battery_percent();
	int n = 0;

	if (watch >= 0) {
		n = snprintf(text, sizeof(text), "%s %d%%", battery_symbol(watch), watch);
		lv_arc_set_value(arc, watch);
		lv_obj_set_style_arc_color(arc, watch <= 15 ? C_RED : C_GREEN, LV_PART_INDICATOR);
	}
	ui_set_visible(arc, watch >= 0);

	if (phone.battery_known) {
		snprintf(text + n, sizeof(text) - n, "%s%s %d%%", n ? "   " : "",
			 phone.charging ? LV_SYMBOL_CHARGE : LV_SYMBOL_CALL, phone.battery);
	}
	ui_set_text(batteries, text);
}

void ui_face_refresh(void)
{
	char text[48];
	struct tm now;
	int unread = notif_store_unread();
	int count = notif_store_count();

	if (timekeeping_local(timekeeping_now(), &now)) {
		snprintf(text, sizeof(text), "%02d:%02d", now.tm_hour, now.tm_min);
		ui_set_text(clock_label, text);
		snprintf(text, sizeof(text), "%02d", now.tm_sec);
		ui_set_text(seconds, text);
		lv_obj_align_to(seconds, clock_label, LV_ALIGN_OUT_RIGHT_BOTTOM, 3, 5);
		if (app_settings.hebrew) {
			snprintf(text, sizeof(text), "%s, %d ב%s", hebrew_days[now.tm_wday],
				 now.tm_mday, hebrew_months[now.tm_mon]);
		} else {
			strftime(text, sizeof(text), "%a, %d %b", &now);
		}
		ui_set_phone_text(date, text);
	} else {
		ui_set_text(clock_label, "--:--");
		ui_set_text(seconds, "");
		ui_set_text(date, bluetooth_is_paired() ? T("Waiting for phone", "ממתין לטלפון")
						      : T("Pair in the app", "הצמד מהאפליקציה"));
	}

	snprintf(text, sizeof(text), T("%d new", "%d חדשות"), unread);
	ui_set_phone_text(pill_label, text);
	ui_set_visible(pill, unread > 0);
	/* When all of them are new, the button already says how many */
	snprintf(text, sizeof(text), "%d", count);
	ui_set_text(waiting_count, text);
	ui_set_visible(waiting, count > unread);
	ui_set_visible(waiting_count, count > unread);

	refresh_status();
	refresh_batteries();
}
