/* Remote control for whatever plays on the phone */
#include "ui/ui_internal.h"

static lv_obj_t *title;
static lv_obj_t *artist;
static lv_obj_t *play_symbol;

static void on_gesture(lv_event_t *e)
{
	if (ui_gesture() == LV_DIR_RIGHT) {
		ui_go(PAGE_FACE);
	}
}

static void on_key(lv_event_t *e)
{
	if (link_media_key((enum media_key)(uintptr_t)lv_event_get_user_data(e)) != 0) {
		ui_toast(T("Not sent", "לא נשלח"), 1500, NULL);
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
	key(page, LV_SYMBOL_VOLUME_MID, 44, MEDIA_VOLUME_DOWN, -32, 78);
	key(page, LV_SYMBOL_VOLUME_MAX, 44, MEDIA_VOLUME_UP, 32, 78);

	return page;
}

void ui_media_refresh(void)
{
	ui_set_phone_text(title, phone.media_active ? phone.media_title : T("Nothing playing", "לא מתנגן כלום"));
	ui_set_phone_text(artist, phone.media_active ? phone.media_artist
			    : phone.ready      ? ""
					       : T("Phone not connected", "הטלפון לא מחובר"));
	ui_set_text(play_symbol, phone.media_playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}
