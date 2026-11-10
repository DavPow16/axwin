/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_LEDS_H
#define LKPI_LINUX_LEDS_H

#include <linux/types.h>
#include <linux/list.h>
#include <linux/rwsem.h>
/* LED class/trigger API: no LEDs on Windows; register calls succeed. */
enum led_brightness { LED_OFF = 0, LED_ON = 1, LED_HALF = 127, LED_FULL = 255 };
struct led_classdev {
	const char *name;
	unsigned int brightness, max_brightness;
	unsigned long flags;
	const char *default_trigger;
	void (*brightness_set)(struct led_classdev *led_cdev, enum led_brightness brightness);
	int (*blink_set)(struct led_classdev *led_cdev, unsigned long *delay_on, unsigned long *delay_off);
};
struct led_trigger {
	const char *name;
	int (*activate)(struct led_classdev *led_cdev);
	void (*deactivate)(struct led_classdev *led_cdev);
	struct list_head led_cdevs;
};
static inline int led_trigger_register(struct led_trigger *t) { (void)t; return 0; }
static inline void led_trigger_unregister(struct led_trigger *t) { (void)t; }
static inline void led_trigger_event(struct led_trigger *t, enum led_brightness b) { (void)t; (void)b; }
static inline void led_trigger_blink_oneshot(struct led_trigger *t, unsigned long on, unsigned long off, int invert) { (void)t; (void)on; (void)off; (void)invert; }
static inline int led_classdev_register(void *parent, struct led_classdev *l) { (void)parent; (void)l; return 0; }
static inline void led_classdev_unregister(struct led_classdev *l) { (void)l; }

#endif
