/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_DEBUGFS_H
#define LKPI_LINUX_DEBUGFS_H

#include <linux/types.h>
#include <linux/err.h>
#include <linux/seq_file.h>
/* debugfs is not available; creation calls return an error pointer. */
struct dentry;
#include <linux/fs.h>
/* attribute files: the getter/setter stay referenced, nothing is created */
#define DEFINE_DEBUGFS_ATTRIBUTE(__fops, __get, __set, __fmt)			\
	static int (*const __fops##_get)(void *, u64 *) __maybe_unused = __get;	\
	static int (*const __fops##_set)(void *, u64) __maybe_unused = __set;	\
	static const struct file_operations __fops = { .owner = NULL }
#define DEFINE_SIMPLE_ATTRIBUTE DEFINE_DEBUGFS_ATTRIBUTE
struct debugfs_blob_wrapper { void *data; unsigned long size; };
#define DEBUGFS_ERR ((struct dentry *)ERR_PTR(-19))
static inline struct dentry *debugfs_create_dir(const char *n, struct dentry *p) { (void)n; (void)p; return DEBUGFS_ERR; }
static inline struct dentry *debugfs_create_file(const char *n, umode_t m, struct dentry *p, void *d, const void *f)
{ (void)n; (void)m; (void)p; (void)d; (void)f; return DEBUGFS_ERR; }
#define debugfs_create_file_unsafe debugfs_create_file
static inline struct dentry *debugfs_create_symlink(const char *n, struct dentry *p, const char *t) { (void)n; (void)p; (void)t; return DEBUGFS_ERR; }
static inline void debugfs_remove(struct dentry *d) { (void)d; }
static inline void debugfs_remove_recursive(struct dentry *d) { (void)d; }
#define debugfs_create_u8(n, m, p, v) do { } while (0)
#define debugfs_create_u16(n, m, p, v) do { } while (0)
#define debugfs_create_u32(n, m, p, v) do { } while (0)
#define debugfs_create_u64(n, m, p, v) do { } while (0)
#define debugfs_create_x8(n, m, p, v) do { } while (0)
#define debugfs_create_x32(n, m, p, v) do { } while (0)
#define debugfs_create_bool(n, m, p, v) do { } while (0)
#define debugfs_create_ulong(n, m, p, v) do { } while (0)
#define debugfs_create_blob(n, m, p, b) DEBUGFS_ERR
static inline struct dentry *debugfs_lookup(const char *n, struct dentry *p) { (void)n; (void)p; return NULL; }
static inline void debugfs_lookup_and_remove(const char *n, struct dentry *p) { (void)n; (void)p; }
static inline struct dentry *debugfs_rename(struct dentry *a, struct dentry *b, struct dentry *c, const char *d) { (void)a; (void)b; (void)c; (void)d; return DEBUGFS_ERR; }

static inline int debugfs_change_name(struct dentry *d, const char *fmt, ...) { (void)d; (void)fmt; return 0; }
#endif
