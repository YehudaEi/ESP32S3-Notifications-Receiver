#include "text/bidi.h"

#include <stdbool.h>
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

void bidi_protect_numbers(char *dst, size_t dst_size, const char *src)
{
	bool rtl = has_rtl(src);
	bool in_number = false;
	size_t out = 0;

	while (*src != '\0') {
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
