#include "ui/ui.h"

#include <string.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "display/display.h"
#include "settings/app_settings.h"
#include "text/bidi.h"
#include "ui/ui_internal.h"
#include "watchdog/watchdog.h"

LOG_MODULE_REGISTER(ui, LOG_LEVEL_INF);

#define ALL_EVENTS         0x00ffffff
#define MAX_SLEEP_MS       50   /* touch sampling while the screen is on */
#define MAX_SLEEP_OFF_MS   1000 /* a touch posts UI_EVT_WAKE, so nothing is missed */
#define SLIDE_MS           180
#define ALERT_SECONDS      10
#define PRESENT_MS         30000 /* after the last touch */

struct phone_state phone;

static K_EVENT_DEFINE(events);
static lv_obj_t *pages[PAGE_COUNT];
static enum ui_page current_page = PAGE_FACE;
static bool screen_on;
static int64_t last_touch = -PRESENT_MS;
static int64_t keep_on_until; /* an alert keeps the screen on without a touch */

void ui_post(uint32_t bits)
{
	k_event_post(&events, bits);
}

/* ---- Helpers ----------------------------------------------------------- */

lv_obj_t *ui_page_create(void)
{
	lv_obj_t *page = lv_obj_create(NULL);

	lv_obj_set_style_bg_color(page, C_BG, 0);
	lv_obj_set_style_text_color(page, C_TEXT, 0);
	lv_obj_set_scrollable(page, false);
	return page;
}

lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color)
{
	lv_obj_t *label = lv_label_create(parent);

	lv_obj_set_style_text_font(label, font, 0);
	lv_obj_set_style_text_color(label, color, 0);
	lv_label_set_text(label, "");
	/* Hebrew runs right to left, decided per text */
	lv_obj_set_style_base_dir(label, LV_BASE_DIR_AUTO, 0);
	return label;
}

lv_obj_t *ui_text_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, int width)
{
	lv_obj_t *label = ui_label(parent, font, color);

	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_width(label, width);
	return label;
}

lv_obj_t *ui_round_button(lv_obj_t *parent, const char *symbol, int size, lv_color_t color,
			  lv_event_cb_t cb, void *user_data)
{
	lv_obj_t *button = lv_button_create(parent);
	lv_obj_t *label = ui_label(button, &lv_font_montserrat_20, C_TEXT);

	lv_obj_set_size(button, size, size);
	lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(button, color, 0);
	lv_obj_set_style_shadow_width(button, 0, 0);
	lv_obj_set_style_pad_all(button, 0, 0);
	lv_obj_set_ext_click_area(button, 6);
	if (strcmp(symbol, UI_SYMBOL_DND) == 0) {
		lv_obj_set_style_text_font(label, &font_moon, 0);
	}
	lv_label_set_text(label, symbol);
	lv_obj_center(label);
	lv_obj_add_event_cb(button, cb, LV_EVENT_CLICKED, user_data);
	return button;
}

void ui_set_text(lv_obj_t *label, const char *text)
{
	if (strcmp(lv_label_get_text(label), text) != 0) {
		lv_label_set_text(label, text);
	}
}

void ui_set_phone_text(lv_obj_t *label, const char *text)
{
	static char fixed[BIDI_PROTECTED_SIZE(sizeof(((struct notification *)0)->text))];

	bidi_protect_numbers(fixed, sizeof(fixed), text);
	ui_set_text(label, fixed);
}

lv_dir_t ui_gesture(void)
{
	lv_indev_t *indev = lv_indev_active();
	lv_dir_t dir = lv_indev_get_gesture_dir(indev);

	/* Otherwise a swipe that started on a button also clicks it */
	lv_indev_wait_release(indev);
	return dir;
}

void ui_set_visible(lv_obj_t *obj, bool visible)
{
	lv_obj_set_hidden(obj, !visible);
}

/* ---- Navigation -------------------------------------------------------- */

enum ui_page ui_current_page(void)
{
	return current_page;
}

bool ui_user_present(void)
{
	return k_uptime_get() - last_touch < PRESENT_MS;
}

void ui_go(enum ui_page page)
{
	static const lv_screen_load_anim_t enter[PAGE_COUNT] = {
		[PAGE_NOTIFS] = LV_SCREEN_LOAD_ANIM_MOVE_TOP,
		[PAGE_QUICK] = LV_SCREEN_LOAD_ANIM_MOVE_BOTTOM,
		[PAGE_MEDIA] = LV_SCREEN_LOAD_ANIM_MOVE_LEFT,
	};
	static const lv_screen_load_anim_t leave[PAGE_COUNT] = {
		[PAGE_NOTIFS] = LV_SCREEN_LOAD_ANIM_MOVE_BOTTOM,
		[PAGE_QUICK] = LV_SCREEN_LOAD_ANIM_MOVE_TOP,
		[PAGE_MEDIA] = LV_SCREEN_LOAD_ANIM_MOVE_RIGHT,
	};
	enum ui_page from = current_page;

	if (page == from) {
		return;
	}
	if (from == PAGE_NOTIFS) {
		ui_notifs_leave();
	}
	ui_menu_close();
	current_page = page;
	if (page == PAGE_FACE) {
		ui_face_refresh(); /* what was read on the way changes the counts */
	}
	lv_screen_load_anim(pages[page], page == PAGE_FACE ? leave[from] : enter[page],
			    screen_on ? SLIDE_MS : 0, 0, false);
}

/* ---- Screen power ------------------------------------------------------ */

static void screen_wake(void)
{
	lv_display_trigger_activity(lv_display_get_default());
	if (screen_on) {
		return;
	}
	screen_on = true;
	lv_refr_now(NULL); /* current content before the light goes on */
	display_set_power(true);
	/* The touch that woke the screen must not press what is under the finger */
	lv_indev_wait_release(lv_indev_get_next(NULL));
}

static void screen_sleep(void)
{
	screen_on = false;
	last_touch = -PRESENT_MS;
	display_set_power(false);
	ui_go(PAGE_FACE);
}

static void check_timeout(void)
{
	uint32_t timeout_ms = app_settings.screen_timeout * MSEC_PER_SEC;

	if (!screen_on || timeout_ms == 0 || ui_overlay_active() ||
	    k_uptime_get() < keep_on_until) {
		return;
	}
	if (lv_display_get_inactive_time(lv_display_get_default()) > timeout_ms) {
		screen_sleep();
	}
}

/* Runs on the input thread. LVGL gets the touch separately, through its own device. */
static void on_input(struct input_event *evt, void *user_data)
{
	if (evt->code == INPUT_BTN_TOUCH && evt->value) {
		ui_post(UI_EVT_WAKE);
	} else if (evt->code == INPUT_KEY_0 && evt->value) {
		ui_post(UI_EVT_BUTTON);
	}
}
INPUT_CALLBACK_DEFINE(NULL, on_input, NULL);
BUILD_ASSERT(CONFIG_INPUT_THREAD_PRIORITY < CONFIG_MAIN_THREAD_PRIORITY,
	     "touches are lost while the screen is drawn");

/* ---- Events ------------------------------------------------------------ */

static void on_alert(bool priority)
{
	if (app_settings.dnd && !priority) {
		return;
	}
	/* Someone in the middle of reading keeps the page: only a hint */
	if (screen_on && current_page == PAGE_NOTIFS && ui_user_present()) {
		ui_notifs_hint_new();
	} else {
		ui_go(PAGE_NOTIFS);
		ui_notifs_show_alert();
	}
	screen_wake();
	keep_on_until = k_uptime_get() + ALERT_SECONDS * MSEC_PER_SEC;
}

static void follow_phone_language(void)
{
	if (phone.language != LANGUAGE_UNKNOWN &&
	    app_settings.hebrew != (phone.language == LANGUAGE_HEBREW)) {
		app_settings.hebrew = !app_settings.hebrew;
		app_settings_save();
		ui_overlay_refresh();
		ui_notifs_refresh();
	}
}

static void handle_events(uint32_t bits)
{
	if (bits & (UI_EVT_LINK | UI_EVT_PHONE | UI_EVT_CALL | UI_EVT_FIND_WATCH)) {
		link_get_state(&phone);
		follow_phone_language();
	}

	if (bits & (UI_EVT_BUTTON | UI_EVT_WAKE)) {
		if (!ui_user_present()) {
			bits |= UI_EVT_NOTIFS; /* what is on the screen now counts as read */
		}
		last_touch = k_uptime_get();
	}
	if (bits & UI_EVT_BUTTON) {
		if (screen_on) {
			ui_menu_close();
			ui_go(PAGE_FACE);
		}
		screen_wake();
	}
	if (bits & (UI_EVT_WAKE | UI_EVT_MOTION)) {
		screen_wake();
	}

	if (bits & UI_EVT_ALERT) {
		on_alert(bits & UI_EVT_ALERT_PRIORITY);
	}

	if (bits & UI_EVT_ANSWER_SENT) {
		if (!ui_notifs_can_undo()) { /* that is on the screen, and matters more */
			ui_toast(T("Sent to phone", "נשלח לטלפון"), 1500, NULL);
		}
	} else if (bits & UI_EVT_ANSWER_LOST) {
		ui_toast(T("Not sent", "לא נשלח"), 3000, NULL);
	}

	if (bits & UI_EVT_PAIR_REJECTED) {
		screen_wake();
		ui_toast(T("Already paired.\nForget phone first", "כבר מוצמד טלפון.\nקודם שכח אותו"), 6000, NULL);
	}

	if (bits & (UI_EVT_PAIRING | UI_EVT_CALL | UI_EVT_FIND_WATCH)) {
		ui_overlay_refresh();
		if (ui_overlay_active()) {
			screen_wake();
		}
	}
	if (bits & UI_EVT_NOTIFS) {
		ui_notifs_refresh();
	}
	if (bits & (UI_EVT_LINK | UI_EVT_PHONE)) {
		ui_quick_refresh();
		ui_media_refresh();
		ui_notifs_check_replies();
	}
	ui_face_refresh();
}

static void on_second(lv_timer_t *timer)
{
	/* The clock steps on whole seconds of uptime. A fixed period drifts and skips one. */
	lv_timer_set_period(timer, MSEC_PER_SEC - k_uptime_get() % MSEC_PER_SEC);
	ui_face_refresh();
}

void ui_init(void)
{
	lv_display_t *display = lv_display_get_default();
	lv_theme_t *theme = lv_theme_default_init(display, C_ACCENT, C_YELLOW, true, &font_small);

	lv_display_set_theme(display, theme);

	pages[PAGE_FACE] = ui_face_create();
	pages[PAGE_NOTIFS] = ui_notifs_create();
	pages[PAGE_QUICK] = ui_quick_create();
	pages[PAGE_MEDIA] = ui_media_create();
	ui_overlay_create();

	link_get_state(&phone);
	ui_face_refresh();
	ui_notifs_refresh();
	ui_quick_refresh();
	ui_media_refresh();

	lv_screen_load(pages[PAGE_FACE]);
	lv_timer_create(on_second, 1000, NULL);

	display_set_backlight(app_settings.brightness);
	screen_wake();
}

void ui_run(void)
{
	LOG_INF("UI running");

	while (true) {
		uint32_t wait = lv_timer_handler();

		wait = MIN(wait, screen_on ? MAX_SLEEP_MS : MAX_SLEEP_OFF_MS);

		uint32_t bits = k_event_wait_safe(&events, ALL_EVENTS, false, K_MSEC(MAX(wait, 1)));

		if (bits != 0) {
			handle_events(bits);
		}
		check_timeout();
		watchdog_feed();
	}
}
