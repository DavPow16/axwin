/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_MODULE_H
#define LKPI_LINUX_MODULE_H

#include <linux/kernel.h>
#include <linux/mutex.h>
#include <linux/list.h>
#include <linux/init.h>
#include <linux/export.h>
#include <linux/moduleparam.h>
#include <linux/stringify.h>
struct module;
#define MODULE_ALIAS_NET_PF_PROTO(pf, proto)
#define MODULE_ALIAS_NET_PF_PROTO_NAME(pf, proto, name)
#define MODULE_LICENSE(x)
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_VERSION(x)
#define MODULE_FIRMWARE(x)
#define MODULE_ALIAS(x)
#define MODULE_SOFTDEP(x)
#define MODULE_IMPORT_NS(x)
#define MODULE_DEVICE_TABLE(type, name)
#define MODULE_INFO(tag, info)
#define KBUILD_MODFILE KBUILD_MODNAME
#define module_name(mod) KBUILD_MODNAME

/*
 * Initcalls. Linux orders initialization by initcall level for built-in
 * code and by load order for modules. Here everything is linked into one
 * image, so each subsystem is compiled with its level (-DLKPI_MODULE_LEVEL,
 * see build/wireless/Makefile) and every init/exit macro in it uses that
 * level:
 *
 *   d  crypto library        (subsys_initcall)
 *   e  cfg80211              (fs_initcall)
 *   f  mac80211              (subsys_initcall)
 *   m  iwlwifi, lkpi users   (module_init; the default)
 *   n  op modes              (iwlmvm, bring-up test; late_initcall)
 *
 * Init calls run in level order; exit calls in reverse. If an init call
 * fails, only the exit calls of lower levels run, so a subsystem whose
 * init never ran is never torn down.
 *
 * On PE the entries go into ".rdata$lkpi_ini_<level>"; the linker sorts
 * ".rdata$*" by name and lkpi/src/linux/init.c brackets the range with
 * markers in "_0" and "_zz". ELF host builds (unit tests) use one section
 * with __start_/__stop_ symbols and sort the entries at run time.
 */
#ifndef LKPI_MODULE_LEVEL
#define LKPI_MODULE_LEVEL m
#endif
typedef int (*lkpi_initcall_t)(void);
typedef void (*lkpi_exitcall_t)(void);
struct lkpi_initcall_entry {
	void *fn;
	char level;
} __attribute__((aligned(4)));
#ifdef _WIN32
#define LKPI_INITCALL_CONST const
#define LKPI_INIT_SECTION(lvl) ".rdata$lkpi_ini_" #lvl
#define LKPI_EXIT_SECTION(lvl) ".rdata$lkpi_exi_" #lvl
#else
#define LKPI_INITCALL_CONST	/* sorted in place at start-up */
#define LKPI_INIT_SECTION(lvl) "lkpi_ini"
#define LKPI_EXIT_SECTION(lvl) "lkpi_exi"
#endif
#define __lkpi_lvl_char(lvl) (#lvl[0])
#define __lkpi_initcall(fn, lvl)						\
	static LKPI_INITCALL_CONST struct lkpi_initcall_entry __lkpi_initcall_##fn __used	\
	__attribute__((section(LKPI_INIT_SECTION(lvl)))) =			\
		{ (void *)(lkpi_initcall_t)(fn), __lkpi_lvl_char(lvl) }
#define __lkpi_exitcall(fn, lvl)						\
	static LKPI_INITCALL_CONST struct lkpi_initcall_entry __lkpi_exitcall_##fn __used	\
	__attribute__((section(LKPI_EXIT_SECTION(lvl)))) =			\
		{ (void *)(lkpi_exitcall_t)(fn), __lkpi_lvl_char(lvl) }
#define _lkpi_initcall(fn, lvl)	__lkpi_initcall(fn, lvl)
#define _lkpi_exitcall(fn, lvl)	__lkpi_exitcall(fn, lvl)
#define module_init(fn)		_lkpi_initcall(fn, LKPI_MODULE_LEVEL)
#define module_exit(fn)		_lkpi_exitcall(fn, LKPI_MODULE_LEVEL)
#define subsys_initcall(fn)	module_init(fn)
#define fs_initcall(fn)		module_init(fn)
#define device_initcall(fn)	module_init(fn)
#define late_initcall(fn)	_lkpi_initcall(fn, n)
#define lkpi_late_exitcall(fn)	_lkpi_exitcall(fn, n)

static inline bool try_module_get(struct module *m) { (void)m; return true; }
static inline void module_put(struct module *m) { (void)m; }
static inline void __module_get(struct module *m) { (void)m; }
static inline int request_module(const char *fmt, ...) { (void)fmt; return -2; }
#define request_module_nowait request_module
#define symbol_get(x) (&(x))
#define symbol_put(x) do { } while (0)
#define IS_MODULE_LOADED(x) 1

#endif
