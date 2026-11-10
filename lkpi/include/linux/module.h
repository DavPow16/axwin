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
 * module_init/module_exit: pointers collected into PE sections
 * ".rdata$lkpi_ini_m" / ".rdata$lkpi_exi_m". The linker sorts
 * ".rdata$*" by name; lkpi/src/linux/init.c brackets them with
 * markers in "_a" and "_z".
 */
typedef int (*lkpi_initcall_t)(void);
typedef void (*lkpi_exitcall_t)(void);
#ifdef _WIN32
#define LKPI_INIT_SECTION ".rdata$lkpi_ini_m"
#define LKPI_EXIT_SECTION ".rdata$lkpi_exi_m"
#else	/* ELF host builds (unit tests): __start_/__stop_ symbols */
#define LKPI_INIT_SECTION "lkpi_ini"
#define LKPI_EXIT_SECTION "lkpi_exi"
#endif
#define module_init(fn)							\
	static const lkpi_initcall_t __lkpi_initcall_##fn __used	\
	__attribute__((section(LKPI_INIT_SECTION))) = fn
#define module_exit(fn)							\
	static const lkpi_exitcall_t __lkpi_exitcall_##fn __used	\
	__attribute__((section(LKPI_EXIT_SECTION))) = fn
#define late_initcall(fn) module_init(fn)
#define subsys_initcall(fn) module_init(fn)

static inline bool try_module_get(struct module *m) { (void)m; return true; }
static inline void module_put(struct module *m) { (void)m; }
static inline void __module_get(struct module *m) { (void)m; }
static inline int request_module(const char *fmt, ...) { (void)fmt; return -2; }
#define request_module_nowait request_module
#define symbol_get(x) (&(x))
#define symbol_put(x) do { } while (0)
#define IS_MODULE_LOADED(x) 1

#endif
