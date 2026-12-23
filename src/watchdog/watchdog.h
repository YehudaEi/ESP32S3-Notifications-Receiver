/* Hardware watchdog, fed by the UI loop: a frozen screen resets the watch */
#ifndef WATCHDOG_H_
#define WATCHDOG_H_

int watchdog_init(void);
void watchdog_feed(void);

#endif /* WATCHDOG_H_ */
