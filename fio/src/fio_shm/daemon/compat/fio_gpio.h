/* fio_gpio.h - the GPIO descriptor type used by fioman.c (struct gpio_desc *faultmon_gpiod).
 * linux/gpio.h in this directory maps to this file; gpio_user.c, which needs the real
 * <linux/gpio.h> uAPI, is built with -idirafter so the system header wins there. */
#ifndef FIO_GPIO_H
#define FIO_GPIO_H
struct gpio_desc;
int  gpiod_cansleep(const struct gpio_desc *d);
void gpiod_set_value(struct gpio_desc *d, int value);
void gpiod_set_value_cansleep(struct gpio_desc *d, int value);
#endif
