/* Panel power and backlight. Drawing belongs to LVGL (src/ui). */
#ifndef DISPLAY_H_
#define DISPLAY_H_

#include <stdbool.h>
#include <stdint.h>

int display_init(void);
void display_set_power(bool on);
void display_set_backlight(uint8_t percent);

#endif /* DISPLAY_H_ */
