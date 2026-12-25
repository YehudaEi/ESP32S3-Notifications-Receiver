/* Remote control for whatever plays on the phone */
#include <stdio.h>
#include <zephyr/kernel.h>

#include "ui/ui_internal.h"

static lv_obj_t *title;
static lv_obj_t *artist;
static lv_obj_t *play_symbol;
static lv_obj_t *rim;
static lv_obj_t *rim_text;
static int64_t volume_until; /* the rim shows the volume, and not the song */

#define VOLUME_MS 2500
#define RIM_MAX   1000

static void show_time(char *out, size_t size, uint32_t ms)
{
	uint32_t s = ms / MSEC_PER_SEC;

	snprintf(out, size, "%u:%02u", s / 60, s % 60);
}

/* The rim is the progress of the song. For a moment after a press or a change it is the
 * volume, in another colour: what the phone reports, never what was asked for.
 */
static void refresh_rim(void)
{
	bool volume = phone.volume_known && k_uptime_get() < volume_until;
	bool song = phone.media_active && phone.media_duration > 0;
	lv_color_t color = volume ? C_YELLOW : C_ACCENT;
	char text[32] = "";
	int value = 0;

	if (volume) {
		snprintf(text, sizeof(text), "%d%%", phone.volume);
		value = phone.volume * RIM_MAX / 100;
	} else if (song) {
		uint32_t position = link_media_position(&phone);
		char now[12];
		char total[12];

		show_time(now, sizeof(now), position);
		show_time(total, sizeof(total), phone.media_duration);
		snprintf(text, sizeof(text), "%s / %s", now, total);
		value = (uint64_t)position * RIM_MAX / phone.media_duration;
	}
	ui_set_text(rim_text, text);
	lv_arc_set_value(rim, value);
	ui_set_visible(rim, volume || song);
	if (!lv_color_eq(lv_obj_get_style_arc_color(rim, LV_PART_INDICATOR), color)) {
		lv_obj_set_style_arc_color(rim, color, LV_PART_INDICATOR);
		lv_obj_set_style_text_color(rim_text, volume ? C_YELLOW : C_TEXT, 0);
	}
}

static void on_tick(lv_timer_t *timer)
{
	if (ui_current_page() == PAGE_MEDIA) {
		refresh_rim();
	}
}

static void on_gesture(lv_event_t *e)
{
	if (ui_gesture() == LV_DIR_RIGHT) {
		ui_go(PAGE_FACE);
	}
}

static void on_key(lv_event_t *e)
{
	enum media_key k = (enum media_key)(uintptr_t)lv_event_get_user_data(e);

	if (link_media_key(k) != 0) {
		ui_toast(T("Not sent", "לא נשלח"), 1500, NULL);
	} else if (k == MEDIA_VOLUME_UP || k == MEDIA_VOLUME_DOWN) {
		/* Also at the limit, where the phone has nothing new to report */
		volume_until = k_uptime_get() + VOLUME_MS;
		refresh_rim();
	}
}

static lv_obj_t *key(lv_obj_t *page, const char *symbol, int size, enum media_key k, int x, int y)
{
	lv_obj_t *button = ui_round_button(page, symbol, size,
					   k == MEDIA_PLAY_PAUSE ? C_ACCENT : C_CARD, on_key,
					   (void *)(uintptr_t)k);

	lv_obj_align(button, LV_ALIGN_CENTER, x, y);
	return button;
}

lv_obj_t *ui_media_create(void)
{
	lv_obj_t *page = ui_page_create();

	lv_obj_add_event_cb(page, on_gesture, LV_EVENT_GESTURE, NULL);

	rim = lv_arc_create(page);
	lv_obj_set_size(rim, UI_SIZE - 6, UI_SIZE - 6);
	lv_obj_center(rim);
	lv_arc_set_range(rim, 0, RIM_MAX);
	lv_arc_set_rotation(rim, 270);
	lv_arc_set_bg_angles(rim, 0, 360);
	lv_obj_remove_style(rim, NULL, LV_PART_KNOB);
	lv_obj_set_clickable(rim, false);
	lv_obj_set_style_arc_width(rim, 4, LV_PART_MAIN);
	lv_obj_set_style_arc_width(rim, 4, LV_PART_INDICATOR);
	lv_obj_set_style_arc_color(rim, C_CARD, LV_PART_MAIN);
	lv_obj_set_style_arc_color(rim, C_ACCENT, LV_PART_INDICATOR);

	title = ui_text_label(page, &font_title, C_TEXT, 170);
	lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
	lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 34);

	artist = ui_text_label(page, &font_body, C_MUTED, 190);
	lv_obj_set_height(artist, 24);
	lv_label_set_long_mode(artist, LV_LABEL_LONG_MODE_DOTS);
	lv_obj_align(artist, LV_ALIGN_TOP_MID, 0, 64);

	key(page, LV_SYMBOL_PREV, 48, MEDIA_PREVIOUS, -70, 12);
	play_symbol = lv_obj_get_child(key(page, LV_SYMBOL_PLAY, 64, MEDIA_PLAY_PAUSE, 0, 12), 0);
	key(page, LV_SYMBOL_NEXT, 48, MEDIA_NEXT, 70, 12);
	key(page, LV_SYMBOL_VOLUME_MID, 44, MEDIA_VOLUME_DOWN, -46, 62);
	key(page, LV_SYMBOL_VOLUME_MAX, 44, MEDIA_VOLUME_UP, 46, 62);
	rim_text = ui_label(page, &font_small, C_TEXT);
	lv_obj_align(rim_text, LV_ALIGN_CENTER, 0, 94);
	lv_timer_create(on_tick, 250, NULL);

	return page;
}

void ui_media_refresh(void)
{
	static int last_volume = -1;
	int volume = phone.volume_known ? phone.volume : -1;

	if (volume >= 0 && last_volume >= 0 && volume != last_volume) {
		volume_until = k_uptime_get() + VOLUME_MS;
	}
	last_volume = volume;
	refresh_rim();

	ui_set_phone_text(title, phone.media_active ? phone.media_title : T("Nothing playing", "לא מתנגן כלום"));
	ui_set_phone_text(artist, phone.media_active ? phone.media_artist
			    : phone.ready      ? ""
					       : T("Phone not connected", "הטלפון לא מחובר"));
	ui_set_text(play_symbol, phone.media_playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}
