/*
 * Emoji in colour, as a fallback of the text fonts. LVGL's own image font is
 * created at run time and allocated, and a fallback has to be a constant.
 * LVGL draws these pictures straight from the flash, without a copy in RAM.
 */
#include <lvgl.h>
#include <stdlib.h>
#include <zephyr/sys/util.h>

#define EMOJI_SIZE  20 /* SIZE in scripts/gen_emoji.py */
#define EMOJI_BYTES (EMOJI_SIZE * EMOJI_SIZE * 3)

struct emoji {
	uint32_t code;
	lv_image_dsc_t image;
};

static const uint8_t pixels[] __aligned(4) = {
#include "emoji.bin.inc"
};

#define EMOJI(index, character)                                                                    \
	{                                                                                          \
		.code = (character),                                                               \
		.image = {                                                                         \
			.header = {                                                                \
				.magic = LV_IMAGE_HEADER_MAGIC,                                    \
				.cf = LV_COLOR_FORMAT_RGB565A8,                                    \
				.w = EMOJI_SIZE,                                                   \
				.h = EMOJI_SIZE,                                                   \
				.stride = EMOJI_SIZE * 2,                                          \
			},                                                                         \
			.data_size = EMOJI_BYTES,                                                  \
			.data = &pixels[(index) * EMOJI_BYTES],                                    \
		},                                                                                 \
	},

static const struct emoji emoji[] = {
#include "emoji_list.h"
};

BUILD_ASSERT(sizeof(pixels) == ARRAY_SIZE(emoji) * EMOJI_BYTES,
	     "emoji.bin and emoji_list.h are not from the same run");

static int compare(const void *key, const void *item)
{
	uint32_t code = *(const uint32_t *)key;
	uint32_t other = ((const struct emoji *)item)->code;

	return (code > other) - (code < other);
}

static bool get_glyph(const lv_font_t *font, lv_font_glyph_dsc_t *glyph, uint32_t code,
		      uint32_t next)
{
	const struct emoji *found =
		bsearch(&code, emoji, ARRAY_SIZE(emoji), sizeof(emoji[0]), compare);

	if (found == NULL) {
		return false;
	}
	glyph->adv_w = EMOJI_SIZE + 2;
	glyph->box_w = EMOJI_SIZE;
	glyph->box_h = EMOJI_SIZE;
	glyph->ofs_x = 1;
	glyph->ofs_y = -4; /* centred on the letters, which stand on the baseline */
	glyph->format = LV_FONT_GLYPH_FORMAT_IMAGE;
	glyph->gid.src = &found->image;
	return true;
}

static const void *get_picture(lv_font_glyph_dsc_t *glyph, lv_draw_buf_t *buffer)
{
	return glyph->gid.src;
}

const lv_font_t font_emoji = {
	.get_glyph_dsc = get_glyph,
	.get_glyph_bitmap = get_picture,
	.line_height = EMOJI_SIZE,
	.base_line = 4,
};
