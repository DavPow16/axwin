/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_RFKILL_H
#define LKPI_LINUX_RFKILL_H

#include <uapi/linux/rfkill.h>
#include <linux/types.h>
/*
 * Minimal rfkill: one object per radio holding the hardware and software
 * block state, with the owner's set_block/poll callbacks. There is no
 * global rfkill switch; the front end toggles software state through
 * lkpi_rfkill_set_soft() (lkpi/src/linux/rfkill.c).
 */
struct device;
struct rfkill;
struct rfkill_ops {
	void (*poll)(struct rfkill *rfkill, void *data);
	void (*query)(struct rfkill *rfkill, void *data);
	int (*set_block)(void *data, bool blocked);
};
struct rfkill *rfkill_alloc(const char *name, struct device *parent, enum rfkill_type type,
			    const struct rfkill_ops *ops, void *ops_data);
int rfkill_register(struct rfkill *rfkill);
void rfkill_unregister(struct rfkill *rfkill);
void rfkill_destroy(struct rfkill *rfkill);
bool rfkill_set_hw_state_reason(struct rfkill *rfkill, bool blocked, enum rfkill_hard_block_reasons reason);
static inline bool rfkill_set_hw_state(struct rfkill *rfkill, bool blocked)
{ return rfkill_set_hw_state_reason(rfkill, blocked, RFKILL_HARD_BLOCK_SIGNAL); }
bool rfkill_set_sw_state(struct rfkill *rfkill, bool blocked);
bool rfkill_blocked(struct rfkill *rfkill);
bool rfkill_soft_blocked(struct rfkill *rfkill);
void rfkill_pause_polling(struct rfkill *rfkill);
void rfkill_resume_polling(struct rfkill *rfkill);
static inline void rfkill_poll(struct rfkill *rfkill) { (void)rfkill; }
int lkpi_rfkill_set_soft(struct rfkill *rfkill, bool blocked);

#endif
