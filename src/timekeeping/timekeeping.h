/* Wall clock, set by the phone on every connection. Lost on reset by design. */
#ifndef TIMEKEEPING_H_
#define TIMEKEEPING_H_

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

void timekeeping_set(uint32_t epoch_utc, int16_t tz_minutes);
bool timekeeping_is_set(void);
uint32_t timekeeping_now(void); /* UTC epoch, 0 until set */
bool timekeeping_local(uint32_t epoch_utc, struct tm *out);

#endif /* TIMEKEEPING_H_ */
