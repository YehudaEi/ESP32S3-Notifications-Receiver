#include <string.h>
#include <zephyr/ztest.h>

#include "battery/battery.h"
#include "bluetooth/signal.h"
#include "text/bidi.h"

#define L "\xe2\x80\x8e"

ZTEST_SUITE(misc, NULL, NULL, NULL, NULL, NULL);

static void check(const char *in, const char *expected)
{
	char out[128];

	bidi_protect_numbers(out, sizeof(out), in);
	zassert_str_equal(out, expected, "got \"%s\"", out);
}

ZTEST(misc, test_numbers_in_hebrew_are_kept_whole)
{
	check("טל 054-1234567, תודה", "טל " L "054-1234567" L ", תודה");
	check("ב-10:30 בערב", "ב-" L "10:30" L " בערב");
	check("חג +972 שמח", "חג " L "+972" L " שמח");
	check("עד 23/12.", "עד " L "23/12" L ".");
}

ZTEST(misc, test_text_that_needs_no_help_is_untouched)
{
	check("call 054-1234567", "call 054-1234567");
	check("עולה 12.50 שקל", "עולה 12.50 שקל");
	check("סעיף 5- סוף", "סעיף 5- סוף");
	check("", "");
}

ZTEST(misc, test_emoji_modifiers_are_not_drawn)
{
	char out[64];

	bidi_protect_numbers(out, sizeof(out), "ok 👍🏻!");
	zassert_str_equal(out, "ok 👍!");
	bidi_protect_numbers(out, sizeof(out), "🤷🏿‍♂️ כן");
	zassert_str_equal(out, "🤷\xef\xb8\x8f כן");
	/* Emoji that share the first bytes, and the signs by themselves, stay */
	bidi_protect_numbers(out, sizeof(out), "🏺 ♂ 👨‍👧");
	zassert_str_equal(out, "🏺 ♂ 👨‍👧");
}

/* Each flag is the character that scripts/gen_emoji.py gives its picture */
ZTEST(misc, test_flag_is_one_character)
{
	char out[64];

	bidi_protect_numbers(out, sizeof(out), "אב 🇮🇱!");
	zassert_str_equal(out, "אב \uE0DB!"); /* I = 8, L = 11 */
	bidi_protect_numbers(out, sizeof(out), "🇦🇦🇿🇿");
	zassert_str_equal(out, "\uE000\uE2A3");
	/* Half a flag, cut at the end of a long message */
	bidi_protect_numbers(out, sizeof(out), "🇮🇱🇮");
	zassert_str_equal(out, "\uE0DB🇮");
}

ZTEST(misc, test_bidi_output_never_overflows)
{
	const char *in = "אב 054-1234567 🇮🇱 גד";

	for (size_t size = 1; size < 40; size++) {
		char out[48];

		memset(out, 'Z', sizeof(out));
		bidi_protect_numbers(out, size, in);
		zassert_true(strlen(out) < size);
		zassert_equal(out[size], 'Z');
	}
}

ZTEST(misc, test_battery_curve)
{
	zassert_equal(battery_mv_to_percent(4300), 100);
	zassert_equal(battery_mv_to_percent(3300), 0);
	zassert_equal(battery_mv_to_percent(0), 0);
	zassert_equal(battery_mv_to_percent(3790), 50);
	for (int mv = 3200; mv < 4300; mv++) {
		zassert_true(battery_mv_to_percent(mv) <= battery_mv_to_percent(mv + 1));
	}
}

ZTEST(misc, test_protected_text_always_fits)
{
	static char text[384];
	static char out[BIDI_PROTECTED_SIZE(sizeof(text))];
	size_t n = 0;

	n += sprintf(text, "א");
	while (n + 3 < sizeof(text)) {
		n += sprintf(&text[n], "+1");
	}
	strcpy(&text[n], "!");
	bidi_protect_numbers(out, sizeof(out), text);
	zassert_equal(out[strlen(out) - 1], '!', "the end was cut");
}

ZTEST(misc, test_wrong_first_reading_is_not_a_weak_signal)
{
	const int8_t near[][5] = {{-106, -65, -64, -66, -65}, {-65, -106, -65, -64, -66}};

	/* As it was on the board, with the phone next to it */
	for (size_t i = 0; i < ARRAY_SIZE(near); i++) {
		struct signal s = {0};

		for (size_t j = 0; j < ARRAY_SIZE(near[i]); j++) {
			signal_update(&s, near[i][j]);
			zassert_false(s.weak, "row %u, reading %u", i, j);
		}
	}
}

ZTEST(misc, test_weak_signal)
{
	struct signal s = {0};

	zassert_false(signal_update(&s, -60));
	zassert_false(signal_update(&s, -95), "one bad reading is not a weak signal");
	zassert_false(s.weak);
	for (int i = 0; i < 10; i++) {
		signal_update(&s, -92);
	}
	zassert_true(s.weak);

	/* Around the limit it stays as it was, in both directions */
	for (int i = 0; i < 20; i++) {
		zassert_false(signal_update(&s, i % 2 ? -87 : -84));
	}
	zassert_true(s.weak);
	zassert_false(signal_update(&s, SIGNAL_UNKNOWN), "no reading is not a strong signal");
	for (int i = 0; i < 10; i++) {
		signal_update(&s, -70);
	}
	zassert_false(s.weak);
	for (int i = 0; i < 20; i++) {
		zassert_false(signal_update(&s, i % 2 ? -87 : -84));
	}

	/* Weak from the start: said with the second reading */
	s = (struct signal){0};
	zassert_false(signal_update(&s, -91));
	zassert_true(signal_update(&s, -91));
	zassert_true(s.weak);
}
