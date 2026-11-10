/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_LOCKDEP_H
#define LKPI_LINUX_LOCKDEP_H

#include <linux/types.h>
struct lock_class_key { int dummy; };
struct lockdep_map { int dummy; };
#define lockdep_assert_held(l)		do { (void)(l); } while (0)
#define lockdep_assert_held_once(l)	do { (void)(l); } while (0)
#define lockdep_assert_not_held(l)	do { (void)(l); } while (0)
#define lockdep_assert_held_write(l)	do { (void)(l); } while (0)
#define lockdep_assert_held_read(l)	do { (void)(l); } while (0)
#define lockdep_assert(c)		do { } while (0)
#define lockdep_assert_once(c)		do { } while (0)
#define lockdep_assert_none_held_once()	do { } while (0)
#define lockdep_is_held(l)		1
#define lockdep_set_class(l, k)		do { (void)(k); } while (0)
#define lockdep_set_class_and_name(l, k, n) do { (void)(k); } while (0)
#define lockdep_set_subclass(l, s)	do { } while (0)
#define lockdep_init_map(m, n, k, s)	do { } while (0)
#define lock_map_acquire(m)		do { } while (0)
#define lock_acquire_exclusive(l, s, t, n, i)	do { } while (0)
#define lock_acquire_shared(l, s, t, n, i)	do { } while (0)
#define lock_release(l, i)		do { } while (0)
#define lock_map_release(m)		do { } while (0)
#define lock_map_acquire_read(m)	do { } while (0)
#define lock_map_acquire_try(m)		do { } while (0)
#define lockdep_register_key(k)		do { } while (0)
#define lockdep_unregister_key(k)	do { } while (0)
#define STATIC_LOCKDEP_MAP_INIT(n, k)	{ 0 }
#define debug_locks 0

#define SINGLE_DEPTH_NESTING 1
#endif
