/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_RFKILL_H
#define LKPI_LINUX_RFKILL_H

#include <uapi/linux/rfkill.h>
#include <linux/types.h>
struct rfkill;
/* No rfkill subsystem; the radio's own kill switch is reported through
 * the wiphy (wiphy_rfkill_set_hw_state). */
static inline void rfkill_pause_polling(struct rfkill *r) { (void)r; }
static inline void rfkill_resume_polling(struct rfkill *r) { (void)r; }
static inline bool rfkill_blocked(struct rfkill *r) { (void)r; return false; }
static inline bool rfkill_soft_blocked(struct rfkill *r) { (void)r; return false; }

#endif
