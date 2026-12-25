# Protocol, version 2

How the phone and the watch talk. Implemented in `src/protocol/protocol.h` and
`AndroidApp/.../Protocol.kt`. Change all three together, and the example below
with its two tests.

## Transport

| | UUID | Access |
| --- | --- | --- |
| Service | `12345678-1234-1234-1234-123456789abc` | advertised |
| RX, phone to watch | `87654321-4321-4321-4321-cba987654321` | write with response |
| TX, watch to phone | `87654322-4321-4321-4321-cba987654321` | indicate: the watch keeps a deletion until the phone confirms it |

Writing to RX and to the TX descriptor needs an authenticated (passkey), LE Secure
Connections link. The standard Battery and Device Information services are there too.

### Connecting

1. An unpaired phone connects and starts the pairing. The watch shows six digits, and
   the user types them on the phone. For a phone it knows, the watch asks for
   encryption by itself.
2. The phone writes the TX descriptor on **every** connection. That is what makes the
   watch send `HELLO`, after any `DISMISS` and `HIDE` it kept while it was out of range.
3. On `HELLO` the phone sends the time, its status, the quick replies, a sync, the
   media and a ringing call. A different `VERSION` ends the conversation.

The watch disconnects a phone that does not get to step 2 within 60 seconds,
and after 20 seconds a phone it does not know while another one is paired.

## Frames

Every write and every indication is one frame: a header byte, then a part of a message.

| Bit | Meaning |
| --- | --- |
| 7 | first frame of a message |
| 6 | last frame of a message |
| 5-0 | sequence number, from 0 in each message, wraps after 63 |

A message is at most 1024 bytes after joining. A missing or repeated frame drops only
that message. Events from the watch always fit one frame of 20 bytes.

## Messages

A command byte, then fields: tag (1 byte), length (2 bytes), value. All integers are
little-endian, text is UTF-8 without a terminator. Unknown commands and fields are
ignored, so fields can be added without a new version.

### Phone to watch

| Code | Command | Fields |
| --- | --- | --- |
| `01` | NOTIFY, add or replace | ID, TIME, REVISION, CATEGORY, FLAGS, ICON, APP, TITLE, TEXT, ACTION (up to 3) |
| `02` | REMOVE | ID |
| `03` | CLEAR | |
| `04` | TIME | TIME, TZ |
| `05` | SYNC_BEGIN | |
| `06` | SYNC_END, removes what was not sent since BEGIN | |
| `07` | FIND_WATCH | ON |
| `08` | PHONE_STATUS | BATTERY, CHARGING, ON (the phone is ringing to be found), LANGUAGE |
| `09` | MEDIA, without TITLE nothing is playing | TITLE, ARTIST, PLAYING, VOLUME, POSITION, DURATION, SPEED |
| `0a` | CALL | ON, ID, TITLE (the caller), APP |
| `0b` | REPLIES, the quick replies | REPLY (up to 6) |
| `0c` | ICON, only after the watch asked for it | ICON, PIXELS |

### Watch to phone

| Code | Event | Fields |
| --- | --- | --- |
| `81` | HELLO | VERSION, BATTERY |
| `82` | DISMISS | ID, REVISION that the user saw. The phone keeps a newer one |
| `83` | DISMISS_ALL, only what the watch was shown | |
| `84` | FIND_PHONE, always answered with PHONE_STATUS | ON |
| `85` | WATCH_FOUND, FIND_WATCH was stopped on the watch | |
| `86` | MEDIA_KEY | KEY: 0 play/pause, 1 next, 2 previous, 3 volume up, 4 volume down |
| `87` | ACTION | ID, INDEX of the action |
| `88` | REPLY | ID, INDEX of the action, KEY: index of the quick reply |
| `89` | CALL_ACTION | ID, KEY: 0 answer, 1 decline, 2 silence |
| `8a` | HIDE, removed only from the watch: the phone keeps it and does not send this REVISION again | ID, REVISION |
| `8b` | HIDE_ALL, only what the watch was shown | |
| `8c` | ICON, it shows a notification with an ICON that it does not have | ICON |

### Fields

| Tag | Name | Value | Kept by the watch |
| --- | --- | --- | --- |
| 1 | ID | 4 bytes | |
| 2 | TIME | 4 bytes, Unix seconds | |
| 3 | CATEGORY | 1 byte: other, message, email, social, calendar, call, alarm | |
| 4 | FLAGS | 1 byte. Bit 0: important. Bit 1: silent, store without alerting | |
| 5 | APP | text | 31 bytes |
| 6 | TITLE | text | 191 bytes, 63 in MEDIA and CALL |
| 7 | TEXT | text | 383 bytes |
| 8 | ACTION | 1 byte (bit 0: takes a reply), then text | 23 bytes |
| 9 | TZ | 2 bytes, signed minutes from UTC | |
| 10 | BATTERY | 1 byte, percent | |
| 11 | CHARGING | 1 byte | |
| 12 | ARTIST | text | 47 bytes |
| 13 | PLAYING | 1 byte | |
| 14 | ON | 1 byte | |
| 15 | REPLY | text | 31 bytes |
| 16 | INDEX | 1 byte | |
| 17 | KEY | 1 byte | |
| 18 | VERSION | 1 byte | |
| 19 | REVISION | 4 bytes. Changes with the content on the phone, also when TEXT looks the same because it is hidden or cut | |
| 20 | LANGUAGE | 1 byte, of the phone: 1 English, 2 Hebrew. The watch follows it | |
| 21 | VOLUME | 1 byte, percent, as it is on the phone now. Without it the watch shows none | |
| 22 | POSITION | 4 bytes, milliseconds, when the message was sent. The watch goes on from there by itself, so it is sent again only after a jump | |
| 23 | DURATION | 4 bytes, milliseconds. Without it the watch shows no progress | |
| 24 | SPEED | 2 bytes, percent: 100 is normal, 0 while the position stands. Without it 0 | |
| 25 | ICON | 4 bytes, the CRC-32 of PIXELS, so an icon that changed has another one | the last 12 used |
| 26 | PIXELS | 800 bytes: 20 rows of 20 pixels, RGB565, on a black background | |

## Example

An important message "Hi" from אמא, in the app "WA", with one reply action "Re":

```
c0                          first and last frame, number 0
01                          NOTIFY
01 04 00 44 33 22 11        ID 0x11223344
02 04 00 e8 03 00 00        TIME 1000
13 04 00 05 00 00 00        REVISION 5
03 01 00 01                 CATEGORY message
04 01 00 01                 FLAGS important
05 02 00 57 41              APP "WA"
06 06 00 d7 90 d7 9e d7 90  TITLE "אמא"
07 02 00 48 69              TEXT "Hi"
08 03 00 01 52 65           ACTION, takes a reply, "Re"
```
