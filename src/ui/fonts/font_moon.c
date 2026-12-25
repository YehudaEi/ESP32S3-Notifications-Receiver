/*******************************************************************************
 * Size: 18 px
 * Bpp: 4
 * Opts: --size 18 --bpp 4 --format lvgl --no-compress --font node_modules/@fontsource/noto-emoji/files/noto-emoji-7-400-normal.woff -r 0x1F319 --lv-font-name font_moon --lv-include lvgl.h -o src/ui/fonts/font_moon.c
 ******************************************************************************/

#ifdef LV_LVGL_H_INCLUDE_SIMPLE
#include "lvgl.h"
#else
#include "lvgl.h"
#endif

#ifndef FONT_MOON
#define FONT_MOON 1
#endif

#if FONT_MOON

/*-----------------
 *    BITMAPS
 *----------------*/

/*Store the image of the glyphs*/
static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {
    /* U+1F319 "🌙" */
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x1, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x8a, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x3, 0x8a, 0x10, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0xa, 0x1b, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0xb0, 0x48, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0xa, 0x0,
    0xb1, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0xb0, 0x6, 0x50, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0xb, 0x0, 0x29, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0xa0, 0x0, 0xa0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x56, 0x0, 0xb, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0xb, 0x0, 0x1,
    0x90, 0x0, 0x0, 0x0, 0x0, 0x0, 0x9, 0x50,
    0x0, 0x47, 0x20, 0x0, 0x0, 0x0, 0x0, 0x9,
    0x70, 0x0, 0x9, 0x28, 0xb4, 0x0, 0x0, 0x1,
    0x6b, 0x40, 0x0, 0x1, 0xa0, 0x1c, 0x6a, 0xbb,
    0xbb, 0xa5, 0x0, 0x0, 0x0, 0xa2, 0x0, 0x59,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x86, 0x0,
    0x0, 0x6a, 0x10, 0x0, 0x0, 0x0, 0x0, 0x97,
    0x0, 0x0, 0x0, 0x3b, 0x71, 0x0, 0x0, 0x17,
    0xb4, 0x0, 0x0, 0x0, 0x0, 0x4, 0x9b, 0xbb,
    0xb9, 0x40, 0x0, 0x0, 0x0
};


/*---------------------
 *  GLYPH DESCRIPTION
 *--------------------*/

static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {
    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,
    {.bitmap_index = 0, .adv_w = 366, .box_w = 19, .box_h = 19, .ofs_x = 2, .ofs_y = -3}
};

/*---------------------
 *  CHARACTER MAPPING
 *--------------------*/



/*Collect the unicode lists and glyph_id offsets*/
static const lv_font_fmt_txt_cmap_t cmaps[] =
{
    {
        .range_start = 127769, .range_length = 1, .glyph_id_start = 1,
        .unicode_list = NULL, .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY
    }
};



/*--------------------
 *  ALL CUSTOM DATA
 *--------------------*/

#if LVGL_VERSION_MAJOR == 8
/*Store all the custom data of the font*/
static  lv_font_fmt_txt_glyph_cache_t cache;
#endif

#if LVGL_VERSION_MAJOR >= 8
static const lv_font_fmt_txt_dsc_t font_dsc = {
#else
static lv_font_fmt_txt_dsc_t font_dsc = {
#endif
    .glyph_bitmap = glyph_bitmap,
    .glyph_dsc = glyph_dsc,
    .cmaps = cmaps,
    .kern_dsc = NULL,
    .kern_scale = 0,
    .cmap_num = 1,
    .bpp = 4,
    .kern_classes = 0,
    .bitmap_format = 0,
#if LVGL_VERSION_MAJOR == 8
    .cache = &cache
#endif
};



/*-----------------
 *  PUBLIC FONT
 *----------------*/

/*Initialize a public general font descriptor*/
#if LVGL_VERSION_MAJOR >= 8
const lv_font_t font_moon = {
#else
lv_font_t font_moon = {
#endif
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,    /*Function pointer to get glyph's data*/
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,    /*Function pointer to get glyph's bitmap*/
    .line_height = 19,          /*The maximum line height required by the font*/
    .base_line = 3,             /*Baseline measured from the bottom of the line*/
#if !(LVGL_VERSION_MAJOR == 6 && LVGL_VERSION_MINOR == 0)
    .subpx = LV_FONT_SUBPX_NONE,
#endif
#if LV_VERSION_CHECK(7, 4, 0) || LVGL_VERSION_MAJOR >= 8
    .underline_position = 11,
    .underline_thickness = 1,
#endif
    .dsc = &font_dsc,          /*The custom font data. Will be accessed by `get_glyph_bitmap/dsc` */
#if LV_VERSION_CHECK(8, 2, 0) || LVGL_VERSION_MAJOR >= 9
    .fallback = NULL,
#endif
    .user_data = NULL,
};



#endif /*#if FONT_MOON*/

