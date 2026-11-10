/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_RWSEM_H
#define LKPI_LINUX_RWSEM_H

#include <linux/mutex.h>
struct rw_semaphore { struct mutex m; };
#define init_rwsem(s) mutex_init(&(s)->m)
#define down_read(s) mutex_lock(&(s)->m)
#define up_read(s) mutex_unlock(&(s)->m)
#define down_write(s) mutex_lock(&(s)->m)
#define up_write(s) mutex_unlock(&(s)->m)
#define DECLARE_RWSEM(name) struct rw_semaphore name = { __MUTEX_INITIALIZER(name.m) }

#endif
