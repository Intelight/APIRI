/* fioman_gpio.h - the fault-monitor GPIO that the kernel module acquired in fio_probe(). */
#ifndef FIOMAN_GPIO_H
#define FIOMAN_GPIO_H

/* Replicates fio_probe(): read the "fiodriver" input line; only if it is LOW (NEMA TS2-1
 * controller) acquire the "faultmon" output line and drive it low.  Sets faultmon_gpiod, which
 * fioman.c tests with IS_ERR_OR_NULL().  Call before fioman_init(). */
void fioman_gpio_init(void);
void fioman_gpio_exit(void);

#endif
