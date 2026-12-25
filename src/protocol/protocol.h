/*
 * Wire protocol between the phone and the watch. Pure code, no Zephyr driver or
 * BLE dependency, so it is covered by tests/unit. The specification is
 * docs/protocol.md; the Android side is Protocol.kt.
 */
#ifndef PROTOCOL_H_
#define PROTOCOL_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PROTO_VERSION 2

/* Frame header: FIRST | LAST | 6-bit sequence number */
#define PROTO_FRAME_FIRST 0x80
#define PROTO_FRAME_LAST  0x40
#define PROTO_SEQ_MASK    0x3f

#define PROTO_MAX_MESSAGE 1024
#define PROTO_MAX_EVENT   19 /* fits a single notification even at the minimum ATT MTU */

enum proto_cmd {
	CMD_NOTIFY = 0x01,
	CMD_REMOVE = 0x02,
	CMD_CLEAR = 0x03,
	CMD_TIME = 0x04,
	CMD_SYNC_BEGIN = 0x05,
	CMD_SYNC_END = 0x06,
	CMD_FIND_WATCH = 0x07,
	CMD_PHONE_STATUS = 0x08,
	CMD_MEDIA = 0x09,
	CMD_CALL = 0x0a,
	CMD_REPLIES = 0x0b,
	CMD_ICON = 0x0c,
};

enum proto_evt {
	EVT_HELLO = 0x81,
	EVT_DISMISS = 0x82,
	EVT_DISMISS_ALL = 0x83,
	EVT_FIND_PHONE = 0x84,
	EVT_WATCH_FOUND = 0x85,
	EVT_MEDIA_KEY = 0x86,
	EVT_ACTION = 0x87,
	EVT_REPLY = 0x88,
	EVT_CALL_ACTION = 0x89,
	EVT_HIDE = 0x8a,
	EVT_HIDE_ALL = 0x8b,
	EVT_ICON = 0x8c,
};

enum proto_tag {
	TAG_ID = 1,
	TAG_TIME = 2,
	TAG_CATEGORY = 3,
	TAG_FLAGS = 4,
	TAG_APP = 5,
	TAG_TITLE = 6,
	TAG_TEXT = 7,
	TAG_ACTION = 8,
	TAG_TZ = 9,
	TAG_BATTERY = 10,
	TAG_CHARGING = 11,
	TAG_ARTIST = 12,
	TAG_PLAYING = 13,
	TAG_ON = 14,
	TAG_REPLY = 15,
	TAG_INDEX = 16,
	TAG_KEY = 17,
	TAG_VERSION = 18,
	TAG_REVISION = 19,
	TAG_LANGUAGE = 20,
	TAG_VOLUME = 21,
	TAG_POSITION = 22,
	TAG_DURATION = 23,
	TAG_SPEED = 24,
	TAG_ICON = 25,
	TAG_PIXELS = 26,
};

/* TAG_FLAGS of CMD_NOTIFY */
#define NOTIFY_FLAG_PRIORITY BIT(0)
#define NOTIFY_FLAG_SILENT   BIT(1) /* already seen on the phone or part of a sync: do not alert */

/* First byte of a TAG_ACTION value */
#define ACTION_FLAG_REPLY BIT(0)

enum language { LANGUAGE_UNKNOWN, LANGUAGE_ENGLISH, LANGUAGE_HEBREW };
enum media_key { MEDIA_PLAY_PAUSE, MEDIA_NEXT, MEDIA_PREVIOUS, MEDIA_VOLUME_UP, MEDIA_VOLUME_DOWN };
enum call_action { CALL_ANSWER, CALL_DECLINE, CALL_SILENCE };

/* Joins frames back into one message */
struct proto_reassembler {
	uint8_t buf[PROTO_MAX_MESSAGE];
	size_t len;
	uint8_t next_seq;
	bool active;
};

void proto_reassembler_reset(struct proto_reassembler *r);

/* Returns the length of a completed message (held in r->buf), 0 when more
 * frames are needed, or a negative errno when the frame was rejected.
 */
int proto_reassembler_push(struct proto_reassembler *r, const uint8_t *frame, size_t len);

struct proto_tlv {
	uint8_t tag;
	uint16_t len;
	const uint8_t *value;
};

struct proto_iter {
	const uint8_t *pos;
	size_t left;
};

/* `msg` includes the command byte */
void proto_iter_init(struct proto_iter *it, const uint8_t *msg, size_t len);

/* Returns 1 and fills `tlv`, 0 at the end, -EBADMSG on a truncated TLV */
int proto_iter_next(struct proto_iter *it, struct proto_tlv *tlv);

/* Little-endian integer of 1..4 bytes. A wrong length yields `fallback`. */
uint32_t proto_tlv_uint(const struct proto_tlv *tlv, size_t expected, uint32_t fallback);

/* Copies text, always terminates, never cuts a UTF-8 sequence in half */
void proto_copy_text(char *dst, size_t dst_size, const uint8_t *src, size_t len);

/* Outgoing event builder. The frame header is included. */
struct proto_event {
	uint8_t buf[1 + PROTO_MAX_EVENT];
	size_t len;
};

void proto_event_init(struct proto_event *evt, enum proto_evt type);
int proto_event_add(struct proto_event *evt, enum proto_tag tag, uint32_t value, size_t size);

#endif /* PROTOCOL_H_ */
