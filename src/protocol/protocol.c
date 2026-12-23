#include "protocol/protocol.h"

#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#define TLV_HEADER 3

void proto_reassembler_reset(struct proto_reassembler *r)
{
	r->len = 0;
	r->next_seq = 0;
	r->active = false;
}

int proto_reassembler_push(struct proto_reassembler *r, const uint8_t *frame, size_t len)
{
	if (len < 2) {
		return -EBADMSG;
	}

	uint8_t header = frame[0];
	uint8_t seq = header & PROTO_SEQ_MASK;

	/* FIRST always restarts, so one lost frame costs one message and not the link */
	if (header & PROTO_FRAME_FIRST) {
		proto_reassembler_reset(r);
		r->active = true;
	}

	if (!r->active || seq != r->next_seq) {
		proto_reassembler_reset(r);
		return -EILSEQ;
	}

	if (r->len + len - 1 > sizeof(r->buf)) {
		proto_reassembler_reset(r);
		return -EMSGSIZE;
	}

	memcpy(&r->buf[r->len], &frame[1], len - 1);
	r->len += len - 1;
	r->next_seq = (seq + 1) & PROTO_SEQ_MASK;

	if (header & PROTO_FRAME_LAST) {
		r->active = false;
		return (int)r->len;
	}

	return 0;
}

void proto_iter_init(struct proto_iter *it, const uint8_t *msg, size_t len)
{
	it->pos = msg + 1;
	it->left = len > 0 ? len - 1 : 0;
}

int proto_iter_next(struct proto_iter *it, struct proto_tlv *tlv)
{
	if (it->left == 0) {
		return 0;
	}
	if (it->left < TLV_HEADER) {
		return -EBADMSG;
	}

	tlv->tag = it->pos[0];
	tlv->len = sys_get_le16(&it->pos[1]);
	tlv->value = it->pos + TLV_HEADER;

	if (tlv->len > it->left - TLV_HEADER) {
		return -EBADMSG;
	}

	it->pos += TLV_HEADER + tlv->len;
	it->left -= TLV_HEADER + tlv->len;
	return 1;
}

uint32_t proto_tlv_uint(const struct proto_tlv *tlv, size_t expected, uint32_t fallback)
{
	uint32_t value = 0;

	if (tlv->len != expected || expected > sizeof(value)) {
		return fallback;
	}
	for (size_t i = 0; i < expected; i++) {
		value |= (uint32_t)tlv->value[i] << (8 * i);
	}
	return value;
}

void proto_copy_text(char *dst, size_t dst_size, const uint8_t *src, size_t len)
{
	size_t n = MIN(len, dst_size - 1);

	/* Step back while the first dropped byte is a continuation byte */
	if (n < len) {
		while (n > 0 && (src[n] & 0xc0) == 0x80) {
			n--;
		}
	}

	memcpy(dst, src, n);
	dst[n] = '\0';
}

void proto_event_init(struct proto_event *evt, enum proto_evt type)
{
	evt->buf[0] = PROTO_FRAME_FIRST | PROTO_FRAME_LAST;
	evt->buf[1] = type;
	evt->len = 2;
}

int proto_event_add(struct proto_event *evt, enum proto_tag tag, uint32_t value, size_t size)
{
	if (size > sizeof(value) || evt->len + TLV_HEADER + size > sizeof(evt->buf)) {
		return -ENOMEM;
	}

	evt->buf[evt->len++] = tag;
	sys_put_le16(size, &evt->buf[evt->len]);
	evt->len += 2;
	for (size_t i = 0; i < size; i++) {
		evt->buf[evt->len++] = (value >> (8 * i)) & 0xff;
	}
	return 0;
}
