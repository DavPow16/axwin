/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_STRING_H
#define LKPI_LINUX_STRING_H

#include <linux/types.h>
#include <linux/compiler.h>
#include <linux/stddef.h>
#include <linux/err.h>
#include <linux/overflow.h>
/* Provided by ntoskrnl (C runtime subset) */
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
void *memchr(const void *, int, size_t);
size_t strlen(const char *);
int strcmp(const char *, const char *);
int strncmp(const char *, const char *, size_t);
char *strcpy(char *, const char *);
char *strncpy(char *, const char *, size_t);
char *strcat(char *, const char *);
char *strncat(char *, const char *, size_t);
char *strchr(const char *, int);
char *strrchr(const char *, int);
char *strstr(const char *, const char *);
#define memcpy(d, s, n) __builtin_memcpy(d, s, n)
#define memset(d, c, n) __builtin_memset(d, c, n)
#define memmove(d, s, n) __builtin_memmove(d, s, n)
#define memcmp(a, b, n) __builtin_memcmp(a, b, n)
/* Provided by lkpi */
size_t strnlen(const char *, size_t);
ssize_t sized_strscpy(char *, const char *, size_t);
#define __strscpy0(dst, src, ...) sized_strscpy(dst, src, sizeof(dst) + __must_be_array(dst))
#define __strscpy1(dst, src, size) sized_strscpy(dst, src, size)
#define strscpy(dst, src, ...) CONCATENATE(__strscpy, COUNT_ARGS(__VA_ARGS__))(dst, src, __VA_ARGS__)
ssize_t strscpy_pad_sized(char *dest, const char *src, size_t count);
#define __strscpy_pad0(dst, src, ...) strscpy_pad_sized(dst, src, sizeof(dst) + __must_be_array(dst))
#define __strscpy_pad1(dst, src, size) strscpy_pad_sized(dst, src, size)
#define strscpy_pad(dst, src, ...) CONCATENATE(__strscpy_pad, COUNT_ARGS(__VA_ARGS__))(dst, src, __VA_ARGS__)
size_t strlcpy(char *, const char *, size_t);
size_t strlcat(char *, const char *, size_t);
int strcasecmp(const char *s1, const char *s2);
int strncasecmp(const char *s1, const char *s2, size_t n);
char *strsep(char **, const char *);
char *strnstr(const char *, const char *, size_t);
char *strnchr(const char *, size_t, int);
char *strchrnul(const char *, int);
char *skip_spaces(const char *);
char *strim(char *);
static inline char *strstrip(char *str) { return strim(str); }
void *memchr_inv(const void *s, int c, size_t n);
char *kstrdup(const char *s, gfp_t gfp) __malloc;
const char *kstrdup_const(const char *s, gfp_t gfp);
char *kstrndup(const char *s, size_t len, gfp_t gfp);
void *kmemdup_noprof(const void *src, size_t len, gfp_t gfp);
#define kmemdup kmemdup_noprof
char *kmemdup_nul(const char *s, size_t len, gfp_t gfp);
void *kmemdup_array(const void *src, size_t count, size_t element_size, gfp_t gfp);
void kfree_const(const void *x);
bool sysfs_streq(const char *s1, const char *s2);
int match_string(const char * const *array, size_t n, const char *string);
#define sysfs_match_string(_a, _s) match_string(_a, ARRAY_SIZE(_a), _s)
static inline void memzero_explicit(void *s, size_t count) { memset(s, 0, count); barrier_data(s); }
static inline bool str_has_prefix_len(const char *str, const char *prefix, size_t *len) { (void)str; (void)prefix; (void)len; return false; }
static inline size_t str_has_prefix(const char *str, const char *prefix)
{ size_t len = strlen(prefix); return strncmp(str, prefix, len) == 0 ? len : 0; }
static inline bool strstarts(const char *str, const char *prefix)
{ return strncmp(str, prefix, strlen(prefix)) == 0; }
char *strreplace(char *str, char old, char new_);
#define memcpy_and_pad(dest, dest_len, src, count, pad) do { \
	size_t __dl = (dest_len), __c = (count); \
	if (__dl > __c) { memcpy(dest, src, __c); memset((char *)(dest) + __c, pad, __dl - __c); } \
	else memcpy(dest, src, __dl); } while (0)
#define memset_after(obj, v, member) \
	memset((u8 *)(obj) + offsetofend(typeof(*(obj)), member), v, \
	       sizeof(*(obj)) - offsetofend(typeof(*(obj)), member))
#define memset_startat(obj, v, member) \
	memset((u8 *)(obj) + offsetof(typeof(*(obj)), member), v, \
	       sizeof(*(obj)) - offsetof(typeof(*(obj)), member))
#define unsafe_memcpy(dst, src, bytes, justification) memcpy(dst, src, bytes)
#define strtomem_pad(dest, src, pad) do { \
	const size_t _dest_len = sizeof(dest); const size_t _src_len = strnlen(src, _dest_len); \
	memcpy_and_pad(dest, _dest_len, src, _src_len, pad); } while (0)
#define strtomem(dest, src) do { \
	const size_t _dest_len = sizeof(dest); \
	memcpy(dest, src, strnlen(src, _dest_len) < _dest_len ? strnlen(src, _dest_len) : _dest_len); } while (0)
static inline void memset32(u32 *s, u32 v, size_t n) { while (n--) *s++ = v; }
static inline void memset64(u64 *s, u64 v, size_t n) { while (n--) *s++ = v; }
#include <linux/args.h>
#include <linux/string_choices.h>

#endif
