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
 * module_init/module_exit: collected into PE sections .lkpi_ini$m /
 * .lkpi_exi$m. The linker sorts grouped sections by the text after '$',
 * so lkpi/src places start/end markers in $a and $z.
 */
typedef int (*lkpi_initcall_t)(void);
typedef void (*lkpi_exitcall_t)(void);
#define module_init(fn)							\
	static lkpi_initcall_t __lkpi_initcall_##fn __used		\
	__attribute__((section(".lkpi_ini$m"))) = fn
#define module_exit(fn)							\
	static lkpi_exitcall_t __lkpi_exitcall_##fn __used		\
	__attribute__((section(".lkpi_exi$m"))) = fn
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
