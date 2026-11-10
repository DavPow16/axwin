/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_JUMP_LABEL_H
#define LKPI_LINUX_JUMP_LABEL_H

#include <linux/types.h>
#include <linux/compiler.h>
/* Static keys without code patching: a plain flag read each time. */
struct static_key { int enabled; };
struct static_key_true { struct static_key key; };
struct static_key_false { struct static_key key; };
#define DEFINE_STATIC_KEY_TRUE(name) struct static_key_true name = { { 1 } }
#define DEFINE_STATIC_KEY_FALSE(name) struct static_key_false name = { { 0 } }
#define DECLARE_STATIC_KEY_TRUE(name) extern struct static_key_true name
#define DECLARE_STATIC_KEY_FALSE(name) extern struct static_key_false name
#define static_key_enabled(k) (READ_ONCE((k)->enabled) > 0)
#define static_key_false(k) unlikely(static_key_enabled(k))
#define static_key_true(k) likely(static_key_enabled(k))
#define static_branch_likely(x) likely(static_key_enabled(&(x)->key))
#define static_branch_unlikely(x) unlikely(static_key_enabled(&(x)->key))
#define static_branch_enable(x) WRITE_ONCE((x)->key.enabled, 1)
#define static_branch_disable(x) WRITE_ONCE((x)->key.enabled, 0)
#define static_branch_inc(x) ((x)->key.enabled++)
#define static_branch_dec(x) ((x)->key.enabled--)

#endif
