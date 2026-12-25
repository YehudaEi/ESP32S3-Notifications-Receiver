#include "text/bidi.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define LRM     "\xe2\x80\x8e"
#define LRM_LEN 3

static bool is_digit(char c)
{
	return c >= '0' && c <= '9';
}

/* Hebrew is U+0590..U+05FF (0xd6 0x90 .. 0xd7 0xbf), Arabic starts at 0xd8 */
static bool has_rtl(const char *s)
{
	for (; *s != '\0'; s++) {
		unsigned char c = *s;

		if (c >= 0xd6 && c <= 0xdb) {
			return true;
		}
	}
	return false;
}

/* Length of a number with inner separators at `s`, or 0 when it needs no help */
static size_t number_span(const char *s)
{
	size_t n = (*s == '+') ? 1 : 0;
	bool split = n > 0;

	if (!is_digit(s[n])) {
		return 0;
	}
	while (true) {
		while (is_digit(s[n])) {
			n++;
		}
		if (s[n] == '\0' || strchr("-:/.,", s[n]) == NULL || !is_digit(s[n + 1])) {
			break;
		}
		split |= s[n] != '.' && s[n] != ',';
		n++;
	}
	return split ? n : 0;
}

/* Length of a part that only changes the emoji before it, or 0. The font has a picture
 * for it, which would be drawn next to the emoji: a skin tone (U+1F3FB..U+1F3FF), and
 * a joiner with a female or male sign.
 */
static size_t emoji_modifier(const char *s)
{
	if (strncmp(s, "\xf0\x9f\x8f", 3) == 0 && (unsigned char)s[3] >= 0xbb &&
	    (unsigned char)s[3] <= 0xbf) {
		return 4;
	}
	if (strncmp(s, "\xe2\x80\x8d\xe2\x99\x80", 6) == 0 ||
	    strncmp(s, "\xe2\x80\x8d\xe2\x99\x82", 6) == 0) {
		return 6;
	}
	return 0;
}

/* The place in A to Z of a letter that flags are made of (U+1F1E6..U+1F1FF), or -1 */
static int flag_letter(const char *s)
{
	unsigned char last;

	if (strncmp(s, "\xf0\x9f\x87", 3) != 0) {
		return -1;
	}
	last = s[3];
	return (last >= 0xa6 && last <= 0xbf) ? last - 0xa6 : -1;
}

void bidi_protect_numbers(char *dst, size_t dst_size, const char *src)
{
	bool rtl = has_rtl(src);
	bool in_number = false;
	size_t out = 0;

	while (*src != '\0') {
		size_t skip = emoji_modifier(src);

		if (skip > 0) {
			src += skip;
			continue;
		}

		int first = flag_letter(src);
		int second = first >= 0 ? flag_letter(src + 4) : -1;

		if (second >= 0) {
			uint32_t flag = EMOJI_FLAGS + 26 * first + second;

			if (out + 3 >= dst_size) {
				break;
			}
			dst[out++] = 0xe0 | (flag >> 12);
			dst[out++] = 0x80 | ((flag >> 6) & 0x3f);
			dst[out++] = 0x80 | (flag & 0x3f);
			src += 8;
			in_number = false;
			continue;
		}

		size_t span = (rtl && !in_number) ? number_span(src) : 0;

		if (span > 0 && out + span + 2 * LRM_LEN < dst_size) {
			memcpy(&dst[out], LRM, LRM_LEN);
			memcpy(&dst[out + LRM_LEN], src, span);
			memcpy(&dst[out + LRM_LEN + span], LRM, LRM_LEN);
			out += span + 2 * LRM_LEN;
			src += span;
			continue;
		}

		in_number = is_digit(*src);

		/* Whole UTF-8 characters only */
		size_t len = 1;

		while (((unsigned char)src[len] & 0xc0) == 0x80) {
			len++;
		}
		if (out + len >= dst_size) {
			break;
		}
		memcpy(&dst[out], src, len);
		out += len;
		src += len;
	}
	dst[out] = '\0';
}
