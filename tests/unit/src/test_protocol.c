#include <errno.h>
#include <string.h>
#include <zephyr/ztest.h>

#include "protocol/protocol.h"

ZTEST_SUITE(protocol, NULL, NULL, NULL, NULL, NULL);

static struct proto_reassembler r;

ZTEST(protocol, test_single_frame)
{
	const uint8_t f[] = {0xc0, 0x03};

	proto_reassembler_reset(&r);
	zassert_equal(proto_reassembler_push(&r, f, sizeof(f)), 1);
	zassert_equal(r.buf[0], 0x03);
}

ZTEST(protocol, test_many_frames_wrap_the_sequence)
{
	/* 100 frames: the 6 bit sequence number goes around */
	proto_reassembler_reset(&r);
	for (int i = 0; i < 100; i++) {
		uint8_t f[] = {(i == 0 ? 0x80 : 0) | (i == 99 ? 0x40 : 0) | (i & 0x3f), i};
		int ret = proto_reassembler_push(&r, f, sizeof(f));

		zassert_equal(ret, i == 99 ? 100 : 0, "frame %d gave %d", i, ret);
	}
	zassert_equal(r.buf[99], 99);
}

ZTEST(protocol, test_lost_frame_drops_only_that_message)
{
	const uint8_t first[] = {0x80, 1, 2};
	const uint8_t third[] = {0x42, 5, 6};
	const uint8_t next[] = {0xc0, 9};

	proto_reassembler_reset(&r);
	zassert_equal(proto_reassembler_push(&r, first, sizeof(first)), 0);
	zassert_equal(proto_reassembler_push(&r, third, sizeof(third)), -EILSEQ);
	zassert_equal(proto_reassembler_push(&r, next, sizeof(next)), 1);
}

ZTEST(protocol, test_new_first_abandons_a_partial_message)
{
	const uint8_t partial[] = {0x80, 1, 2};
	const uint8_t whole[] = {0xc0, 7};

	proto_reassembler_reset(&r);
	proto_reassembler_push(&r, partial, sizeof(partial));
	zassert_equal(proto_reassembler_push(&r, whole, sizeof(whole)), 1);
	zassert_equal(r.buf[0], 7);
}

ZTEST(protocol, test_bad_frames)
{
	const uint8_t header_only[] = {0xc0};
	const uint8_t middle[] = {0x01, 5};
	uint8_t big[201] = {0x80};

	proto_reassembler_reset(&r);
	zassert_equal(proto_reassembler_push(&r, header_only, 0), -EBADMSG);
	zassert_equal(proto_reassembler_push(&r, header_only, 1), -EBADMSG);
	zassert_equal(proto_reassembler_push(&r, middle, 2), -EILSEQ, "no FIRST before it");

	/* 5 * 200 fits in 1024, the sixth does not */
	for (int i = 0; i < 5; i++) {
		big[0] = (i == 0 ? 0x80 : 0) | i;
		zassert_equal(proto_reassembler_push(&r, big, sizeof(big)), 0);
	}
	big[0] = 5;
	zassert_equal(proto_reassembler_push(&r, big, sizeof(big)), -EMSGSIZE);
}

ZTEST(protocol, test_tlv_iteration)
{
	const uint8_t m[] = {0x01, TAG_ID, 4, 0, 1, 2, 3, 4, TAG_TITLE, 0, 0};
	struct proto_iter it;
	struct proto_tlv t;

	proto_iter_init(&it, m, sizeof(m));
	zassert_equal(proto_iter_next(&it, &t), 1);
	zassert_equal(proto_tlv_uint(&t, 4, 0), 0x04030201);
	zassert_equal(proto_tlv_uint(&t, 1, 42), 42, "wrong size must give the fallback");
	zassert_equal(proto_iter_next(&it, &t), 1);
	zassert_equal(t.len, 0);
	zassert_equal(proto_iter_next(&it, &t), 0);
}

ZTEST(protocol, test_truncated_tlv)
{
	const uint8_t no_header[] = {0x01, TAG_ID, 4};
	const uint8_t no_value[] = {0x01, TAG_TITLE, 5, 0, 'a', 'b'};
	const uint8_t huge[] = {0x01, TAG_TITLE, 0xff, 0xff, 'a'};
	struct proto_iter it;
	struct proto_tlv t;

	proto_iter_init(&it, no_header, sizeof(no_header));
	zassert_equal(proto_iter_next(&it, &t), -EBADMSG);
	proto_iter_init(&it, no_value, sizeof(no_value));
	zassert_equal(proto_iter_next(&it, &t), -EBADMSG);
	proto_iter_init(&it, huge, sizeof(huge));
	zassert_equal(proto_iter_next(&it, &t), -EBADMSG);
}

ZTEST(protocol, test_text_is_cut_between_characters)
{
	const char *shalom = "שלום"; /* 8 bytes */
	char out[8];

	proto_copy_text(out, 8, (const uint8_t *)shalom, 8);
	zassert_str_equal(out, "שלו", "7 bytes of room hold 3 letters");
	proto_copy_text(out, 7, (const uint8_t *)shalom, 8);
	zassert_str_equal(out, "שלו");
	proto_copy_text(out, 4, (const uint8_t *)"👍", 4);
	zassert_str_equal(out, "", "half an emoji is nothing");
	proto_copy_text(out, 8, (const uint8_t *)"abc", 3);
	zassert_str_equal(out, "abc");
}

ZTEST(protocol, test_largest_event_fits_one_notification)
{
	struct proto_event e;

	proto_event_init(&e, EVT_REPLY);
	zassert_ok(proto_event_add(&e, TAG_ID, 0x11223344, 4));
	zassert_ok(proto_event_add(&e, TAG_INDEX, 2, 1));
	zassert_ok(proto_event_add(&e, TAG_KEY, 5, 1));
	zassert_true(e.len <= 20);
	zassert_equal(proto_event_add(&e, TAG_ID, 0, 4), -ENOMEM);
}
