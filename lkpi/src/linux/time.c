/*
 * Time: jiffies, ktime, delays, timer_list and hrtimer.
 * Timers are NT KTIMER + KDPC; callbacks run at DISPATCH_LEVEL like
 * Linux softirq timers.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/jiffies.h>
#include <linux/ktime.h>
#include <linux/delay.h>
#include <linux/timer.h>
#include <linux/hrtimer.h>
#include <linux/spinlock.h>
#include <lkpi/os.h>

#define NT_TICKS_PER_JIFFY	(10000000 / HZ)

volatile unsigned long jiffies;
static u64 lkpi_jiffies_base;	/* interrupt time (jiffies) at init */

/* storage for the 1 ms tick that keeps "jiffies" current */
static u64 lkpi_tick_timer[LKPI_OS_KTIMER_SIZE / 8];
static u64 lkpi_tick_dpc[LKPI_OS_KDPC_SIZE / 8];

static u64 lkpi_raw_jiffies(void)
{
	return lkpi_os_interrupt_time() / NT_TICKS_PER_JIFFY;
}

u64 get_jiffies_64(void)
{
	return lkpi_raw_jiffies() - lkpi_jiffies_base;
}

static void lkpi_tick(void *ctx)
{
	(void)ctx;
	WRITE_ONCE(jiffies, (unsigned long)get_jiffies_64());
}

void lkpi_time_init(void)
{
	/*
	 * Start jiffies 5 minutes before wrap, like Linux does, so wrap
	 * handling gets exercised early instead of after 49 days.
	 */
	lkpi_jiffies_base = lkpi_raw_jiffies() + (u64)300 * HZ - 0x100000000ULL;
	lkpi_tick(NULL);
	lkpi_os_set_timer_resolution_1ms(1);
	lkpi_os_timer_init(lkpi_tick_timer);
	lkpi_os_dpc_init(lkpi_tick_dpc, lkpi_tick, NULL);
	lkpi_os_timer_set(lkpi_tick_timer, lkpi_tick_dpc, NT_TICKS_PER_JIFFY, 1);
}

void lkpi_time_exit(void)
{
	lkpi_os_timer_cancel(lkpi_tick_timer);
	lkpi_os_dpc_remove(lkpi_tick_dpc);
	lkpi_os_flush_dpcs();
	lkpi_os_set_timer_resolution_1ms(0);
}

u64 lkpi_ktime_get_ns(void)
{
	return lkpi_os_interrupt_time() * 100;
}

u64 lkpi_ktime_get_real_ns(void)
{
	/* NT epoch 1601-01-01 -> Unix epoch 1970-01-01 */
	return (lkpi_os_system_time() - 116444736000000000ULL) * 100;
}

void lkpi_udelay(unsigned long usecs)
{
	lkpi_os_stall_us(usecs);
}

void msleep(unsigned int msecs)
{
	if (lkpi_in_atomic()) {
		WARN_ON_ONCE(1);
		lkpi_os_stall_us(msecs * 1000UL);
		return;
	}
	lkpi_os_sleep((lkpi_os_s64)msecs * 10000);
}

/* ---- timer_list ---- */

static DEFINE_SPINLOCK(lkpi_timer_init_lock);

static void lkpi_timer_fire(void *ctx)
{
	struct timer_list *t = ctx;

	WRITE_ONCE(t->running, 1);
	WRITE_ONCE(t->pending, 0);
	barrier();
	if (t->function)
		t->function(t);
	barrier();
	WRITE_ONCE(t->running, 0);
}

static void lkpi_timer_ready(struct timer_list *t)
{
	if (likely(READ_ONCE(t->flags) & LKPI_TIMER_READY))
		return;
	spin_lock(&lkpi_timer_init_lock);
	if (!(t->flags & LKPI_TIMER_READY)) {
		lkpi_os_timer_init(t->ktimer);
		lkpi_os_dpc_init(t->kdpc, lkpi_timer_fire, t);
		t->flags |= LKPI_TIMER_READY;
	}
	spin_unlock(&lkpi_timer_init_lock);
}

void lkpi_timer_setup(struct timer_list *t, void (*fn)(struct timer_list *), unsigned int flags)
{
	t->function = fn;
	t->flags = flags & ~LKPI_TIMER_READY;
	t->pending = 0;
	t->running = 0;
	t->expires = 0;
	lkpi_timer_ready(t);
}

int mod_timer(struct timer_list *t, unsigned long expires)
{
	long delta = (long)(expires - (unsigned long)get_jiffies_64());
	int was;

	lkpi_timer_ready(t);
	t->expires = expires;
	WRITE_ONCE(t->pending, 1);
	was = lkpi_os_timer_set(t->ktimer, t->kdpc,
				(lkpi_os_s64)(delta > 0 ? delta : 0) * NT_TICKS_PER_JIFFY, 0);
	return was;
}

void add_timer(struct timer_list *t)
{
	mod_timer(t, t->expires);
}

int timer_delete(struct timer_list *t)
{
	int was;

	if (!(READ_ONCE(t->flags) & LKPI_TIMER_READY))
		return 0;
	was = lkpi_os_timer_cancel(t->ktimer);
	was |= lkpi_os_dpc_remove(t->kdpc);	/* expired but callback not yet run */
	WRITE_ONCE(t->pending, 0);
	return was;
}

int timer_delete_sync(struct timer_list *t)
{
	int was = timer_delete(t);

	/* callback may be running on another CPU */
	while (READ_ONCE(t->running)) {
		if (lkpi_in_atomic())
			__asm__ __volatile__("pause");
		else
			lkpi_os_yield();
	}
	return was;
}

/* ---- hrtimer ---- */

#define LKPI_HRT_READY 1

static void lkpi_hrtimer_arm(struct hrtimer *t)
{
	s64 delta = t->expires - ktime_get();

	t->state = 1;
	lkpi_os_timer_set(t->ktimer, t->kdpc, delta > 0 ? delta / 100 : 0, 0);
}

static void lkpi_hrtimer_fire(void *ctx)
{
	struct hrtimer *t = ctx;
	enum hrtimer_restart r;

	WRITE_ONCE(t->running, 1);
	t->state = 0;
	r = t->function(t);
	if (r == HRTIMER_RESTART)
		lkpi_hrtimer_arm(t);
	WRITE_ONCE(t->running, 0);
}

void hrtimer_setup(struct hrtimer *t, enum hrtimer_restart (*function)(struct hrtimer *),
		   clockid_t clock_id, enum hrtimer_mode mode)
{
	(void)clock_id;
	t->function = function;
	t->mode = mode;
	t->state = 0;
	t->running = 0;
	t->expires = 0;
	lkpi_os_timer_init(t->ktimer);
	lkpi_os_dpc_init(t->kdpc, lkpi_hrtimer_fire, t);
	t->lkpi_flags = LKPI_HRT_READY;
}

void hrtimer_start(struct hrtimer *t, ktime_t tim, const enum hrtimer_mode mode)
{
	t->expires = (mode & HRTIMER_MODE_REL) ? ktime_add(ktime_get(), tim) : tim;
	lkpi_hrtimer_arm(t);
}

int hrtimer_try_to_cancel(struct hrtimer *t)
{
	int was;

	if (READ_ONCE(t->running))
		return -1;
	was = lkpi_os_timer_cancel(t->ktimer) | lkpi_os_dpc_remove(t->kdpc);
	t->state = 0;
	return was;
}

int hrtimer_cancel(struct hrtimer *t)
{
	int was = lkpi_os_timer_cancel(t->ktimer) | lkpi_os_dpc_remove(t->kdpc);

	while (READ_ONCE(t->running)) {
		if (lkpi_in_atomic())
			__asm__ __volatile__("pause");
		else
			lkpi_os_yield();
		/* a restarting callback may have re-armed it */
		was |= lkpi_os_timer_cancel(t->ktimer) | lkpi_os_dpc_remove(t->kdpc);
	}
	t->state = 0;
	return was;
}

bool hrtimer_active(const struct hrtimer *t)
{
	return READ_ONCE(t->state) || READ_ONCE(t->running);
}

u64 hrtimer_forward_now(struct hrtimer *t, ktime_t interval)
{
	ktime_t now = ktime_get();
	u64 n;

	if (t->expires > now || interval <= 0)
		return 0;
	n = div64_u64(now - t->expires, interval) + 1;
	t->expires += n * interval;
	return n;
}

ktime_t hrtimer_get_remaining(const struct hrtimer *t)
{
	return t->expires - ktime_get();
}
