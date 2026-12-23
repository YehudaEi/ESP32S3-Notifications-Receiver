/* User preferences, persistent across resets */
#ifndef APP_SETTINGS_H_
#define APP_SETTINGS_H_

#include <stdbool.h>
#include <stdint.h>

struct app_settings {
	uint8_t brightness;       /* percent */
	uint16_t screen_timeout;  /* seconds, 0 keeps the screen on */
	bool dnd;                 /* only priority notifications light the screen */
	bool wake_on_motion;
	bool hebrew;              /* follows the phone */
};

int app_settings_init(void);

/* Used and changed from the UI thread. Other threads read single fields only. */
extern struct app_settings app_settings;

/* Writes flash: call when a value is final, not on every slider step */
void app_settings_save(void);

#endif /* APP_SETTINGS_H_ */
