#ifndef BATTERY_H_
#define BATTERY_H_

void battery_init(void);

/* 0..100, or a negative errno when the board has no battery measurement */
int battery_percent(void);

/* Open-circuit estimate for a single Li-Po cell */
int battery_mv_to_percent(int mv);

#endif /* BATTERY_H_ */
