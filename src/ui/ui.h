/* The user interface. Everything here runs on the UI thread, except ui_post(). */
#ifndef UI_H_
#define UI_H_

#include "ui/ui_events.h"

void ui_init(void);
void ui_run(void); /* never returns */

#endif /* UI_H_ */
