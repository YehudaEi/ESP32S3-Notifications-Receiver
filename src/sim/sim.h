/* Stand-in for the phone on boards without Bluetooth (native_sim) */
#ifndef SIM_H_
#define SIM_H_

#ifdef CONFIG_APP_SIM
void sim_init(void);
#else
static inline void sim_init(void)
{
}
#endif

#endif /* SIM_H_ */
