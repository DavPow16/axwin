/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_SEQ_FILE_H
#define LKPI_LINUX_SEQ_FILE_H

#include <linux/types.h>
struct seq_file { char *buf; size_t size, count; void *private; };
__printf(2, 3) void seq_printf(struct seq_file *m, const char *fmt, ...);
static inline void seq_puts(struct seq_file *m, const char *s) { (void)m; (void)s; }
static inline void seq_putc(struct seq_file *m, char c) { (void)m; (void)c; }

#endif
