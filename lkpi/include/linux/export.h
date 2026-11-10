/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_EXPORT_H
#define LKPI_LINUX_EXPORT_H

#include <linux/types.h>
#define EXPORT_SYMBOL(sym)
#define EXPORT_SYMBOL_GPL(sym)
#define EXPORT_SYMBOL_NS(sym, ns)
#define EXPORT_SYMBOL_NS_GPL(sym, ns)
#define EXPORT_SYMBOL_IF_KUNIT(sym)
#define EXPORT_SYMBOL_FOR_MODULES(sym, mods)
#define VISIBLE_IF_KUNIT static
struct module;
#define THIS_MODULE ((struct module *)0)

#endif
