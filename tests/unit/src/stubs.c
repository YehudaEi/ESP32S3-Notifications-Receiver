#include "stubs.h"

#include <errno.h>
#include <limits.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>

#include "battery/battery.h"
#include "link/link.h"
#include "ui/ui_events.h"

uint8_t sent[32][20];
size_t sent_len[32];
int sent_count;
int transport_error;
void (*on_sent)(void);
bool transport_loses;
uint32_t last_sent_token;
int sent_room;
uint32_t posted;

int transport_send(const uint8_t *data, size_t len, uint32_t token)
{
	if (transport_error) {
		return transport_error;
	}
	if (sent_room == 0) {
		return -ENOMEM;
	}
	sent_room--;
	if (sent_count < (int)ARRAY_SIZE(sent) && len <= sizeof(sent[0])) {
		memcpy(sent[sent_count], data, len);
		sent_len[sent_count++] = len;
	}
	last_sent_token = token;
	if (token != 0 && !transport_loses) {
		link_delivered(token);
	}
	if (on_sent != NULL) {
		on_sent();
	}
	return 0;
}

int battery_percent(void)
{
	return 87;
}

void ui_post(uint32_t events)
{
	posted |= events;
}

void stubs_reset(void)
{
	sent_count = 0;
	transport_error = 0;
	transport_loses = false;
	sent_room = INT_MAX;
	on_sent = NULL;
	posted = 0;
}

void msg_begin(struct msg *m, uint8_t cmd)
{
	m->buf[0] = cmd;
	m->len = 1;
}

void msg_add(struct msg *m, uint8_t tag, const void *value, size_t len)
{
	m->buf[m->len++] = tag;
	sys_put_le16(len, &m->buf[m->len]);
	m->len += 2;
	memcpy(&m->buf[m->len], value, len);
	m->len += len;
}

void msg_u8(struct msg *m, uint8_t tag, uint8_t v)
{
	msg_add(m, tag, &v, 1);
}

void msg_u32(struct msg *m, uint8_t tag, uint32_t v)
{
	uint8_t b[4];

	sys_put_le32(v, b);
	msg_add(m, tag, b, 4);
}

void msg_str(struct msg *m, uint8_t tag, const char *s)
{
	msg_add(m, tag, s, strlen(s));
}

int msg_send(const struct msg *m, size_t frame_size)
{
	uint8_t frame[512];
	uint8_t seq = 0;
	int ret = 0;

	for (size_t off = 0; off < m->len; off += frame_size - 1) {
		size_t n = MIN(m->len - off, frame_size - 1);

		frame[0] = (off == 0 ? PROTO_FRAME_FIRST : 0) |
			   (off + n == m->len ? PROTO_FRAME_LAST : 0) | (seq++ & PROTO_SEQ_MASK);
		memcpy(&frame[1], &m->buf[off], n);
		ret = link_receive(frame, n + 1);
	}
	return ret;
}
