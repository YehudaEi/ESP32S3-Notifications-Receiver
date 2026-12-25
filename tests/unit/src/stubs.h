#ifndef STUBS_H_
#define STUBS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol/protocol.h"

/* What the code under test sent to the phone, and posted to the UI */
extern uint8_t sent[32][20];
extern size_t sent_len[32];
extern int sent_count;
extern int transport_error;
extern bool transport_loses; /* accepted, and the link breaks before it arrives */
extern uint32_t last_sent_token;
extern int sent_room; /* how many more events can be sent before the buffers run out */
extern void (*on_sent)(void); /* the phone answers before the sender goes on */
extern uint32_t posted;

void stubs_reset(void);

/* Message builder for the phone side */
struct msg {
	uint8_t buf[PROTO_MAX_MESSAGE];
	size_t len;
};
void msg_begin(struct msg *m, uint8_t cmd);
void msg_add(struct msg *m, uint8_t tag, const void *value, size_t len);
void msg_u8(struct msg *m, uint8_t tag, uint8_t v);
void msg_u32(struct msg *m, uint8_t tag, uint32_t v);
void msg_str(struct msg *m, uint8_t tag, const char *s);
int msg_send(const struct msg *m, size_t frame_size); /* result of the last frame */

#endif /* STUBS_H_ */
