/*
 * The icons of the apps, as the phone sent them. Only the last ones used are kept:
 * the watch asks for the others again. Thread safe: the BLE thread writes, the UI
 * thread reads copies.
 */
#ifndef ICONS_H_
#define ICONS_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ICON_SIZE  20                          /* pixels, each way */
#define ICON_BYTES (ICON_SIZE * ICON_SIZE * 2) /* RGB565, little-endian */

/* `id` is of the picture itself, so an icon that changed has another one. 0 is none. */
void icons_put(uint32_t id, const uint8_t *pixels);
bool icons_get(uint32_t id, uint8_t *pixels);
void icons_clear(void);

#endif /* ICONS_H_ */
