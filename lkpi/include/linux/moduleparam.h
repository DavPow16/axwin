/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_MODULEPARAM_H
#define LKPI_LINUX_MODULEPARAM_H

#include <linux/types.h>
/* Module parameters become plain globals with their default values.
 * (A registry-backed implementation can hook in here later.) */
#define module_param(name, type, perm)
#define module_param_named(name, value, type, perm)
#define module_param_named_unsafe(name, value, type, perm)
#define module_param_unsafe(name, type, perm)
#define module_param_array(name, type, nump, perm)
#define module_param_string(name, string, len, perm)
#define module_param_cb(name, ops, arg, perm)
#define MODULE_PARM_DESC(_parm, desc)
struct kernel_param;
struct kernel_param_ops {
	unsigned int flags;
	int (*set)(const char *val, const struct kernel_param *kp);
	int (*get)(char *buffer, const struct kernel_param *kp);
	void (*free)(void *arg);
};

static inline void kernel_param_lock(struct module *mod) { (void)mod; }
static inline void kernel_param_unlock(struct module *mod) { (void)mod; }
#endif
