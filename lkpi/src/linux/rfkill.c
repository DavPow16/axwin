// SPDX-License-Identifier: GPL-2.0-only
/* Minimal per-radio rfkill object (see linux/rfkill.h). */
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/rfkill.h>

struct rfkill {
	spinlock_t lock;
	const struct rfkill_ops *ops;
	void *data;
	enum rfkill_type type;
	unsigned long hard_reasons;
	bool soft;
	bool registered;
	char name[32];
};

struct rfkill *rfkill_alloc(const char *name, struct device *parent, enum rfkill_type type,
			    const struct rfkill_ops *ops, void *ops_data)
{
	struct rfkill *r;

	(void)parent;
	if (WARN_ON(!ops || !ops->set_block))
		return NULL;
	r = kzalloc(sizeof(*r), GFP_KERNEL);
	if (!r)
		return NULL;
	spin_lock_init(&r->lock);
	r->ops = ops;
	r->data = ops_data;
	r->type = type;
	strscpy(r->name, name, sizeof(r->name));
	return r;
}

int rfkill_register(struct rfkill *r)
{
	r->registered = true;
	return 0;
}

void rfkill_unregister(struct rfkill *r)
{
	r->registered = false;
}

void rfkill_destroy(struct rfkill *r)
{
	kfree(r);
}

bool rfkill_set_hw_state_reason(struct rfkill *r, bool blocked, enum rfkill_hard_block_reasons reason)
{
	unsigned long flags;
	bool ret;

	spin_lock_irqsave(&r->lock, flags);
	if (blocked)
		r->hard_reasons |= reason;
	else
		r->hard_reasons &= ~(unsigned long)reason;
	ret = r->hard_reasons || r->soft;
	spin_unlock_irqrestore(&r->lock, flags);
	pr_info("rfkill: %s hardware %s (reason 0x%lx)\n", r->name,
		blocked ? "blocked" : "unblocked", (unsigned long)reason);
	return ret;
}

bool rfkill_set_sw_state(struct rfkill *r, bool blocked)
{
	unsigned long flags;
	bool ret;

	spin_lock_irqsave(&r->lock, flags);
	r->soft = blocked;
	ret = r->hard_reasons || r->soft;
	spin_unlock_irqrestore(&r->lock, flags);
	return ret;
}

bool rfkill_blocked(struct rfkill *r)
{
	return r && (READ_ONCE(r->hard_reasons) || READ_ONCE(r->soft));
}

bool rfkill_soft_blocked(struct rfkill *r)
{
	return r && READ_ONCE(r->soft);
}

void rfkill_pause_polling(struct rfkill *r) { (void)r; }
void rfkill_resume_polling(struct rfkill *r) { (void)r; }

/* Front-end radio on/off switch: process context only. */
int lkpi_rfkill_set_soft(struct rfkill *r, bool blocked)
{
	int ret;

	if (READ_ONCE(r->hard_reasons) && !blocked)
		return -EPERM;
	ret = r->ops->set_block(r->data, blocked);
	if (!ret)
		rfkill_set_sw_state(r, blocked);
	return ret;
}
