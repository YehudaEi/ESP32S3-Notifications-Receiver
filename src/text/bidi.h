#ifndef TEXT_BIDI_H_
#define TEXT_BIDI_H_

#include <stddef.h>

/*
 * LVGL reverses the parts of 054-1234567, 10:30 or 23/12 inside right-to-left
 * text. Wrapping such numbers in LEFT-TO-RIGHT MARKs keeps them whole. Text
 * without right-to-left letters needs none.
 * Skin tones and genders of emoji are left out: LVGL draws them as emoji of their own.
 * A flag is two letters, and LVGL looks up one character at a time. It becomes one
 * character here, EMOJI_FLAGS + 26 * first + second, that font_emoji has the flag for.
 */
#define EMOJI_FLAGS 0xE000 /* private use, up to U+E2A3. FLAGS in scripts/gen_emoji.py */

#define BIDI_PROTECTED_SIZE(src_size) (4 * (src_size)) /* the worst case: "+1+1+1" */

void bidi_protect_numbers(char *dst, size_t dst_size, const char *src);

#endif /* TEXT_BIDI_H_ */
