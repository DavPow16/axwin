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
 * Initcalls. Linux orders module initialization by load order: iwlmvm
 * can only load after iwlwifi, because it uses iwlwifi's symbols. Here
 * everything is linked into one image, so the order is explicit:
 *
 *   module_init()          level "m": core modules (iwlwifi, lkpi users)
 *   late_initcall()        level "n": modules that use them (op modes)
 *
 * Exit calls run in reverse, so lkpi_late_exitcall() (level "n") runs
 * before module_exit() (level "m").
 *
 * On PE the pointers go into ".rdata$lkpi_ini_<level>"; the linker sorts
 * ".rdata$*" by name and lkpi/src/linux/init.c brackets the range with
 * markers in "_a" and "_z". ELF host builds (unit tests) use one
 * section per level with __start_/__stop_ symbols.
 */
typedef int (*lkpi_initcall_t)(void);
typedef void (*lkpi_exitcall_t)(void);
#ifdef _WIN32
#define LKPI_INIT_SECTION(lvl) ".rdata$lkpi_ini_" #lvl
#define LKPI_EXIT_SECTION(lvl) ".rdata$lkpi_exi_" #lvl
#else
#define LKPI_INIT_SECTION(lvl) "lkpi_ini_" #lvl
#define LKPI_EXIT_SECTION(lvl) "lkpi_exi_" #lvl
#endif
#define __lkpi_initcall(fn, lvl)					\
	static const lkpi_initcall_t __lkpi_initcall_##fn __used	\
	__attribute__((section(LKPI_INIT_SECTION(lvl)))) = fn
#define __lkpi_exitcall(fn, lvl)					\
	static const lkpi_exitcall_t __lkpi_exitcall_##fn __used	\
	__attribute__((section(LKPI_EXIT_SECTION(lvl)))) = fn
#define module_init(fn)		__lkpi_initcall(fn, m)
#define module_exit(fn)		__lkpi_exitcall(fn, m)
#define late_initcall(fn)	__lkpi_initcall(fn, n)
#define lkpi_late_exitcall(fn)	__lkpi_exitcall(fn, n)
#define subsys_initcall(fn)	module_init(fn)

static inline bool try_module_get(struct module *m) { (void)m; return true; }
static inline void module_put(struct module *m) { (void)m; }
static inline void __module_get(struct module *m) { (void)m; }
static inline int request_module(const char *fmt, ...) { (void)fmt; return -2; }
#define request_module_nowait request_module
#define symbol_get(x) (&(x))
#define symbol_put(x) do { } while (0)
#define IS_MODULE_LOADED(x) 1

#endif
