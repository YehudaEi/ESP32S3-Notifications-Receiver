#ifndef UI_INTERNAL_H_
#define UI_INTERNAL_H_

#include <lvgl.h>
#include <stdbool.h>
#include <stdint.h>
#include <zephyr/sys/util.h>

#include "link/link.h"
#include "notifications/notifications.h"
#include "settings/app_settings.h"

#define UI_SIZE 240

/* The watch's own text, in the language of the phone */
#define T(english, hebrew_text) (app_settings.hebrew ? (hebrew_text) : (english))

#define C_BG      lv_color_hex(0x000000)
#define C_CARD    lv_color_hex(0x1f2329)
#define C_TEXT    lv_color_hex(0xffffff)
#define C_MUTED   lv_color_hex(0x9aa0a6)
#define C_ACCENT  lv_color_hex(0x4c8dff)
#define C_GREEN   lv_color_hex(0x34c759)
#define C_RED     lv_color_hex(0xff453a)
#define C_YELLOW  lv_color_hex(0xffb020)

/* Rubik (Latin, Hebrew, Cyrillic) with Noto Color Emoji as a fallback: scripts/gen_fonts.sh */
LV_FONT_DECLARE(font_small);  /* 14 px */
LV_FONT_DECLARE(font_body);   /* 18 px */
LV_FONT_DECLARE(font_title);  /* 22 px, medium */
LV_FONT_DECLARE(font_clock);  /* 60 px, digits and colon only */

/* Do not disturb: the crescent moon, in one colour from Noto Emoji */
LV_FONT_DECLARE(font_moon); /* 18 px */
#define UI_SYMBOL_DND "\xf0\x9f\x8c\x99"

enum ui_page { PAGE_FACE, PAGE_NOTIFS, PAGE_QUICK, PAGE_MEDIA, PAGE_COUNT };

/* The latest link state, refreshed by ui.c before any refresh function runs */
extern struct phone_state phone;

void ui_go(enum ui_page page);
enum ui_page ui_current_page(void);
bool ui_user_present(void); /* touched the watch in the last moments */

/* Building blocks */
lv_obj_t *ui_page_create(void);
lv_obj_t *ui_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color);
lv_obj_t *ui_text_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, int width);
lv_obj_t *ui_round_button(lv_obj_t *parent, const char *symbol, int size, lv_color_t color,
			  lv_event_cb_t cb, void *user_data);
void ui_set_text(lv_obj_t *label, const char *text); /* redraws only on a real change */
void ui_set_phone_text(lv_obj_t *label, const char *text); /* text that came from the phone */
lv_dir_t ui_gesture(void); /* direction of the swipe being handled, and ends the touch */
void ui_set_visible(lv_obj_t *obj, bool visible);

/* Pages */
lv_obj_t *ui_face_create(void);
void ui_face_refresh(void);
lv_obj_t *ui_notifs_create(void);
void ui_notifs_refresh(void);
bool ui_notifs_can_undo(void);
void ui_notifs_check_replies(void);
void ui_notifs_show_alert(void); /* the newest one that lit the screen */
void ui_notifs_hint_new(void);      /* without replacing what is being read */
void ui_notifs_leave(void);
lv_obj_t *ui_quick_create(void);
void ui_quick_refresh(void);
lv_obj_t *ui_media_create(void);
void ui_media_refresh(void);

/* Overlays: drawn above every page, highest priority first */
void ui_overlay_create(void);
void ui_overlay_refresh(void); /* pairing, call, find watch */
bool ui_overlay_active(void);  /* keeps the screen on */
void ui_toast(const char *text, uint32_t ms, void (*on_tap)(void));
void ui_toast_hide(void);

/* A list of choices over the current page. `titles` is copied. */
void ui_menu_open(const char *const *titles, int count, void (*on_pick)(int index));
void ui_menu_close(void);

#endif /* UI_INTERNAL_H_ */
