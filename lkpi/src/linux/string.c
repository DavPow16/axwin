/*
 * C string/memory functions and small kernel lib helpers (lib/string.c,
 * lib/hexdump.c, lib/kstrtox.c, lib/bsearch.c, lib/sort.c, lib/find_bit.c
 * equivalents). Self-contained: nothing here is imported from ntoskrnl,
 * so semantics match Linux exactly.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/hex.h>
#include <linux/kstrtox.h>
#include <linux/sort.h>
#include <linux/bsearch.h>
#include <linux/bitops.h>
#include <linux/bitmap.h>
#include <linux/errno.h>
#include <linux/ctype.h>

#undef memcpy
#undef memset
#undef memmove
#undef memcmp

/* ---- mem* (GCC may also emit calls to these) ---- */

void *memcpy(void *dst, const void *src, size_t n)
{
	void *ret = dst;

	__asm__ __volatile__("rep movsb"
			     : "+D"(dst), "+S"(src), "+c"(n) : : "memory");
	return ret;
}

void *memset(void *dst, int c, size_t n)
{
	void *ret = dst;

	__asm__ __volatile__("rep stosb"
			     : "+D"(dst), "+c"(n) : "a"(c) : "memory");
	return ret;
}

void *memmove(void *dst, const void *src, size_t n)
{
	u8 *d = dst;
	const u8 *s = src;

	if (d <= s || d >= s + n)
		return memcpy(dst, src, n);
	d += n;
	s += n;
	while (n--)
		*--d = *--s;
	return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
	const u8 *x = a, *y = b;

	for (; n; n--, x++, y++)
		if (*x != *y)
			return *x - *y;
	return 0;
}

void *memchr(const void *s, int c, size_t n)
{
	const u8 *p = s;

	for (; n; n--, p++)
		if (*p == (u8)c)
			return (void *)p;
	return NULL;
}

void *memchr_inv(const void *s, int c, size_t n)
{
	const u8 *p = s;

	for (; n; n--, p++)
		if (*p != (u8)c)
			return (void *)p;
	return NULL;
}

/* ---- str* ---- */

size_t strlen(const char *s)
{
	const char *p = s;

	while (*p)
		p++;
	return p - s;
}

size_t strnlen(const char *s, size_t max)
{
	size_t n = 0;

	while (n < max && s[n])
		n++;
	return n;
}

int strcmp(const char *a, const char *b)
{
	for (;; a++, b++) {
		if (*a != *b)
			return (u8)*a < (u8)*b ? -1 : 1;
		if (!*a)
			return 0;
	}
}

int strncmp(const char *a, const char *b, size_t n)
{
	for (; n; n--, a++, b++) {
		if (*a != *b)
			return (u8)*a < (u8)*b ? -1 : 1;
		if (!*a)
			break;
	}
	return 0;
}

int strcasecmp(const char *a, const char *b)
{
	int c1, c2;

	do {
		c1 = tolower(*a++);
		c2 = tolower(*b++);
	} while (c1 == c2 && c1 != 0);
	return c1 - c2;
}

int strncasecmp(const char *a, const char *b, size_t n)
{
	int c1 = 0, c2 = 0;

	while (n--) {
		c1 = tolower(*a++);
		c2 = tolower(*b++);
		if (c1 != c2 || !c1)
			break;
	}
	return c1 - c2;
}

char *strcpy(char *d, const char *s)
{
	char *r = d;

	while ((*d++ = *s++))
		;
	return r;
}

char *strncpy(char *d, const char *s, size_t n)
{
	char *r = d;

	while (n && (*d = *s)) {
		d++; s++; n--;
	}
	while (n--)
		*d++ = 0;
	return r;
}

char *strcat(char *d, const char *s)
{
	strcpy(d + strlen(d), s);
	return d;
}

char *strncat(char *d, const char *s, size_t n)
{
	char *p = d + strlen(d);

	while (n-- && *s)
		*p++ = *s++;
	*p = 0;
	return d;
}

size_t strlcpy(char *d, const char *s, size_t size)
{
	size_t len = strlen(s);

	if (size) {
		size_t n = len >= size ? size - 1 : len;

		memcpy(d, s, n);
		d[n] = 0;
	}
	return len;
}

size_t strlcat(char *d, const char *s, size_t size)
{
	size_t dl = strnlen(d, size);

	if (dl == size)
		return dl + strlen(s);
	return dl + strlcpy(d + dl, s, size - dl);
}

ssize_t sized_strscpy(char *d, const char *s, size_t count)
{
	size_t i;

	if (count == 0)
		return -E2BIG;
	for (i = 0; i < count; i++) {
		d[i] = s[i];
		if (!s[i])
			return i;
	}
	d[count - 1] = 0;
	return -E2BIG;
}

ssize_t strscpy_pad_sized(char *d, const char *s, size_t count)
{
	ssize_t n = sized_strscpy(d, s, count);
	size_t used = n < 0 ? count : (size_t)n + 1;

	if (used < count)
		memset(d + used, 0, count - used);
	return n;
}

char *strchr(const char *s, int c)
{
	for (; *s != (char)c; s++)
		if (!*s)
			return NULL;
	return (char *)s;
}

char *strchrnul(const char *s, int c)
{
	while (*s && *s != (char)c)
		s++;
	return (char *)s;
}

char *strnchr(const char *s, size_t n, int c)
{
	for (; n-- && *s; s++)
		if (*s == (char)c)
			return (char *)s;
	return NULL;
}

char *strrchr(const char *s, int c)
{
	const char *last = NULL;

	do {
		if (*s == (char)c)
			last = s;
	} while (*s++);
	return (char *)last;
}

char *strnstr(const char *s1, const char *s2, size_t len)
{
	size_t l2 = strlen(s2);

	if (!l2)
		return (char *)s1;
	while (len >= l2) {
		len--;
		if (!memcmp(s1, s2, l2))
			return (char *)s1;
		s1++;
	}
	return NULL;
}

char *strstr(const char *s1, const char *s2)
{
	return strnstr(s1, s2, strlen(s1));
}

char *strsep(char **s, const char *ct)
{
	char *sbegin = *s, *end;

	if (!sbegin)
		return NULL;
	end = sbegin;
	while (*end && !strchr(ct, *end))
		end++;
	if (*end) {
		*end = 0;
		*s = end + 1;
	} else {
		*s = NULL;
	}
	return sbegin;
}

char *skip_spaces(const char *str)
{
	while (isspace(*str))
		++str;
	return (char *)str;
}

char *strim(char *s)
{
	size_t size = strlen(s);
	char *end;

	if (!size)
		return s;
	end = s + size - 1;
	while (end >= s && isspace(*end))
		end--;
	*(end + 1) = 0;
	return skip_spaces(s);
}

char *strreplace(char *str, char old, char new_)
{
	char *s = str;

	for (; *s; ++s)
		if (*s == old)
			*s = new_;
	return s;
}

bool sysfs_streq(const char *s1, const char *s2)
{
	while (*s1 && *s1 == *s2) {
		s1++;
		s2++;
	}
	if (*s1 == *s2)
		return true;
	if (!*s1 && *s2 == '\n' && !s2[1])
		return true;
	if (*s1 == '\n' && !s1[1] && !*s2)
		return true;
	return false;
}

int match_string(const char * const *array, size_t n, const char *string)
{
	size_t i;

	for (i = 0; i < n; i++) {
		if (!array[i])
			break;
		if (!strcmp(array[i], string))
			return i;
	}
	return -EINVAL;
}

/* ---- allocation-backed string helpers ---- */

char *kstrdup(const char *s, gfp_t gfp)
{
	size_t len;
	char *buf;

	if (!s)
		return NULL;
	len = strlen(s) + 1;
	buf = kmalloc(len, gfp);
	if (buf)
		memcpy(buf, s, len);
	return buf;
}

const char *kstrdup_const(const char *s, gfp_t gfp)
{
	return kstrdup(s, gfp);
}

void kfree_const(const void *x)
{
	kfree(x);
}

char *kstrndup(const char *s, size_t max, gfp_t gfp)
{
	size_t len;
	char *buf;

	if (!s)
		return NULL;
	len = strnlen(s, max);
	buf = kmalloc(len + 1, gfp);
	if (buf) {
		memcpy(buf, s, len);
		buf[len] = 0;
	}
	return buf;
}

void *kmemdup_noprof(const void *src, size_t len, gfp_t gfp)
{
	void *p = kmalloc(len, gfp);

	if (p)
		memcpy(p, src, len);
	return p;
}

void *kmemdup_array(const void *src, size_t count, size_t element_size, gfp_t gfp)
{
	return kmemdup(src, size_mul(element_size, count), gfp);
}

char *kmemdup_nul(const char *s, size_t len, gfp_t gfp)
{
	char *buf;

	if (!s)
		return NULL;
	buf = kmalloc(len + 1, gfp);
	if (buf) {
		memcpy(buf, s, len);
		buf[len] = 0;
	}
	return buf;
}

/* ---- ctype ---- */

const unsigned char _ctype[] = {
_C,_C,_C,_C,_C,_C,_C,_C,				/* 0-7 */
_C,_C|_S,_C|_S,_C|_S,_C|_S,_C|_S,_C,_C,			/* 8-15 */
_C,_C,_C,_C,_C,_C,_C,_C,				/* 16-23 */
_C,_C,_C,_C,_C,_C,_C,_C,				/* 24-31 */
_S|_SP,_P,_P,_P,_P,_P,_P,_P,				/* 32-39 */
_P,_P,_P,_P,_P,_P,_P,_P,				/* 40-47 */
_D,_D,_D,_D,_D,_D,_D,_D,				/* 48-55 */
_D,_D,_P,_P,_P,_P,_P,_P,				/* 56-63 */
_P,_U|_X,_U|_X,_U|_X,_U|_X,_U|_X,_U|_X,_U,		/* 64-71 */
_U,_U,_U,_U,_U,_U,_U,_U,				/* 72-79 */
_U,_U,_U,_U,_U,_U,_U,_U,				/* 80-87 */
_U,_U,_U,_P,_P,_P,_P,_P,				/* 88-95 */
_P,_L|_X,_L|_X,_L|_X,_L|_X,_L|_X,_L|_X,_L,		/* 96-103 */
_L,_L,_L,_L,_L,_L,_L,_L,				/* 104-111 */
_L,_L,_L,_L,_L,_L,_L,_L,				/* 112-119 */
_L,_L,_L,_P,_P,_P,_P,_C,				/* 120-127 */
0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,			/* 128-143 */
0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,			/* 144-159 */
_S|_SP,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,	/* 160-175 */
_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,_P,	/* 176-191 */
_U,_U,_U,_U,_U,_U,_U,_U,_U,_U,_U,_U,_U,_U,_U,_U,	/* 192-207 */
_U,_U,_U,_U,_U,_U,_U,_P,_U,_U,_U,_U,_U,_U,_U,_L,	/* 208-223 */
_L,_L,_L,_L,_L,_L,_L,_L,_L,_L,_L,_L,_L,_L,_L,_L,	/* 224-239 */
_L,_L,_L,_L,_L,_L,_L,_P,_L,_L,_L,_L,_L,_L,_L,_L};	/* 240-255 */

/* ---- hex ---- */

const char hex_asc[] = "0123456789abcdef";
const char hex_asc_upper[] = "0123456789ABCDEF";

int hex_to_bin(unsigned char ch)
{
	if (ch >= '0' && ch <= '9')
		return ch - '0';
	ch = tolower(ch);
	if (ch >= 'a' && ch <= 'f')
		return ch - 'a' + 10;
	return -1;
}

int hex2bin(u8 *dst, const char *src, size_t count)
{
	while (count--) {
		int hi = hex_to_bin(*src++), lo;

		if (hi < 0)
			return -EINVAL;
		lo = hex_to_bin(*src++);
		if (lo < 0)
			return -EINVAL;
		*dst++ = (hi << 4) | lo;
	}
	return 0;
}

char *bin2hex(char *dst, const void *src, size_t count)
{
	const unsigned char *_src = src;

	while (count--)
		dst = hex_byte_pack(dst, *_src++);
	return dst;
}

/* ---- kstrto* ---- */

static int lkpi_parse_ull(const char *s, unsigned int base, unsigned long long *res)
{
	unsigned long long acc = 0;
	int any = 0;

	if (s[0] == '+')
		s++;
	if (base == 0) {
		if (s[0] == '0' && tolower(s[1]) == 'x' && isxdigit(s[2])) {
			base = 16;
			s += 2;
		} else if (s[0] == '0') {
			base = 8;
		} else {
			base = 10;
		}
	} else if (base == 16 && s[0] == '0' && tolower(s[1]) == 'x') {
		s += 2;
	}
	for (; *s && *s != '\n'; s++) {
		int v = hex_to_bin(*s);

		if (v < 0 || (unsigned int)v >= base)
			return -EINVAL;
		if (acc > (~0ULL - v) / base)
			return -ERANGE;
		acc = acc * base + v;
		any = 1;
	}
	if (!any || (*s == '\n' && s[1]))
		return -EINVAL;
	*res = acc;
	return 0;
}

int kstrtoull(const char *s, unsigned int base, unsigned long long *res)
{
	return lkpi_parse_ull(s, base, res);
}

int kstrtoll(const char *s, unsigned int base, long long *res)
{
	unsigned long long t;
	int rv;

	if (s[0] == '-') {
		rv = lkpi_parse_ull(s + 1, base, &t);
		if (rv)
			return rv;
		if ((long long)-t > 0)
			return -ERANGE;
		*res = -t;
	} else {
		rv = lkpi_parse_ull(s, base, &t);
		if (rv)
			return rv;
		if ((long long)t < 0)
			return -ERANGE;
		*res = t;
	}
	return 0;
}

#define LKPI_KSTRTO_U(name, type, max)					\
int name(const char *s, unsigned int base, type *res)			\
{									\
	unsigned long long t; int rv = kstrtoull(s, base, &t);		\
	if (rv) return rv;						\
	if (t > (max)) return -ERANGE;					\
	*res = (type)t; return 0;					\
}
#define LKPI_KSTRTO_S(name, type, min, max)				\
int name(const char *s, unsigned int base, type *res)			\
{									\
	long long t; int rv = kstrtoll(s, base, &t);			\
	if (rv) return rv;						\
	if (t < (min) || t > (max)) return -ERANGE;			\
	*res = (type)t; return 0;					\
}
LKPI_KSTRTO_U(_kstrtoul, unsigned long, ULONG_MAX)
LKPI_KSTRTO_S(_kstrtol, long, LONG_MIN, LONG_MAX)
LKPI_KSTRTO_U(kstrtouint, unsigned int, UINT_MAX)
LKPI_KSTRTO_S(kstrtoint, int, INT_MIN, INT_MAX)
LKPI_KSTRTO_U(kstrtou16, u16, U16_MAX)
LKPI_KSTRTO_S(kstrtos16, s16, S16_MIN, S16_MAX)
LKPI_KSTRTO_U(kstrtou8, u8, U8_MAX)
LKPI_KSTRTO_S(kstrtos8, s8, S8_MIN, S8_MAX)

int kstrtobool(const char *s, bool *res)
{
	if (!s)
		return -EINVAL;
	switch (s[0]) {
	case 'y': case 'Y': case 't': case 'T': case '1':
		*res = true;
		return 0;
	case 'n': case 'N': case 'f': case 'F': case '0':
		*res = false;
		return 0;
	case 'o': case 'O':
		switch (s[1]) {
		case 'n': case 'N':
			*res = true;
			return 0;
		case 'f': case 'F':
			*res = false;
			return 0;
		}
		break;
	}
	return -EINVAL;
}

/* user copies never happen on Windows (no debugfs/sysfs writers) */
int kstrtouint_from_user(const char __user *s, size_t count, unsigned int base, unsigned int *res)
{
	(void)s; (void)count; (void)base; (void)res;
	return -EFAULT;
}

int kstrtobool_from_user(const char __user *s, size_t count, bool *res)
{
	(void)s; (void)count; (void)res;
	return -EFAULT;
}

unsigned long long simple_strtoull(const char *cp, char **endp, unsigned int base)
{
	unsigned long long r = 0;

	if (!base)
		base = cp[0] == '0' ? (tolower(cp[1]) == 'x' ? 16 : 8) : 10;
	if (base == 16 && cp[0] == '0' && tolower(cp[1]) == 'x')
		cp += 2;
	for (; isxdigit(*cp); cp++) {
		unsigned int v = hex_to_bin(*cp);

		if (v >= base)
			break;
		r = r * base + v;
	}
	if (endp)
		*endp = (char *)cp;
	return r;
}

unsigned long simple_strtoul(const char *cp, char **endp, unsigned int base)
{
	return simple_strtoull(cp, endp, base);
}

long simple_strtol(const char *cp, char **endp, unsigned int base)
{
	if (*cp == '-')
		return -(long)simple_strtoul(cp + 1, endp, base);
	return simple_strtoul(cp, endp, base);
}

long long simple_strtoll(const char *cp, char **endp, unsigned int base)
{
	if (*cp == '-')
		return -(long long)simple_strtoull(cp + 1, endp, base);
	return simple_strtoull(cp, endp, base);
}

/* ---- bsearch / sort ---- */

void *bsearch(const void *key, const void *base, size_t num, size_t size, cmp_func_t cmp)
{
	const char *pivot;
	int result;

	while (num > 0) {
		pivot = (const char *)base + (num >> 1) * size;
		result = cmp(key, pivot);
		if (result == 0)
			return (void *)pivot;
		if (result > 0) {
			base = pivot + size;
			num--;
		}
		num >>= 1;
	}
	return NULL;
}

static void lkpi_swap_bytes(void *a, void *b, size_t size)
{
	u8 *x = a, *y = b, t;

	while (size--) {
		t = *x;
		*x++ = *y;
		*y++ = t;
	}
}

/* heapsort, as in lib/sort.c: O(n log n), no recursion, no allocation */
void sort_r(void *base, size_t num, size_t size, cmp_r_func_t cmp_func,
	    swap_r_func_t swap_func, const void *priv)
{
	char *b = base;
	size_t i, n = num * size, c, r;

	if (num < 2)
		return;
	for (i = (num / 2 - 1) * size; ; i -= size) {
		for (r = i; r * 2 + size < n; r = c) {
			c = r * 2 + size;
			if (c < n - size && cmp_func(b + c, b + c + size, priv) < 0)
				c += size;
			if (cmp_func(b + r, b + c, priv) >= 0)
				break;
			if (swap_func)
				swap_func(b + r, b + c, size, priv);
			else
				lkpi_swap_bytes(b + r, b + c, size);
		}
		if (i == 0)
			break;
	}
	for (i = n - size; i > 0; i -= size) {
		if (swap_func)
			swap_func(b, b + i, size, priv);
		else
			lkpi_swap_bytes(b, b + i, size);
		for (r = 0; r * 2 + size < i; r = c) {
			c = r * 2 + size;
			if (c < i - size && cmp_func(b + c, b + c + size, priv) < 0)
				c += size;
			if (cmp_func(b + r, b + c, priv) >= 0)
				break;
			if (swap_func)
				swap_func(b + r, b + c, size, priv);
			else
				lkpi_swap_bytes(b + r, b + c, size);
		}
	}
}

struct lkpi_sort_wrap { cmp_func_t cmp; swap_func_t swp; };

static int lkpi_sort_cmp(const void *a, const void *b, const void *priv)
{
	return ((const struct lkpi_sort_wrap *)priv)->cmp(a, b);
}

static void lkpi_sort_swap(void *a, void *b, int size, const void *priv)
{
	((const struct lkpi_sort_wrap *)priv)->swp(a, b, size);
}

void sort(void *base, size_t num, size_t size, cmp_func_t cmp_func, swap_func_t swap_func)
{
	struct lkpi_sort_wrap w = { cmp_func, swap_func };

	sort_r(base, num, size, lkpi_sort_cmp, swap_func ? lkpi_sort_swap : NULL, &w);
}

/* ---- bit search (lib/find_bit.c) ---- */

unsigned long _find_next_bit(const unsigned long *addr, unsigned long size, unsigned long offset)
{
	unsigned long tmp;

	if (offset >= size)
		return size;
	tmp = addr[offset / BITS_PER_LONG] & (~0UL << (offset & (BITS_PER_LONG - 1)));
	offset &= ~(BITS_PER_LONG - 1);
	while (!tmp) {
		offset += BITS_PER_LONG;
		if (offset >= size)
			return size;
		tmp = addr[offset / BITS_PER_LONG];
	}
	return min(offset + __ffs(tmp), size);
}

unsigned long _find_next_zero_bit(const unsigned long *addr, unsigned long size, unsigned long offset)
{
	unsigned long tmp;

	if (offset >= size)
		return size;
	tmp = ~addr[offset / BITS_PER_LONG] & (~0UL << (offset & (BITS_PER_LONG - 1)));
	offset &= ~(BITS_PER_LONG - 1);
	while (!tmp) {
		offset += BITS_PER_LONG;
		if (offset >= size)
			return size;
		tmp = ~addr[offset / BITS_PER_LONG];
	}
	return min(offset + __ffs(tmp), size);
}

unsigned long _find_last_bit(const unsigned long *addr, unsigned long size)
{
	while (size) {
		unsigned long idx = (size - 1) / BITS_PER_LONG;
		unsigned long val = addr[idx];

		if ((size & (BITS_PER_LONG - 1)) != 0)
			val &= ~0UL >> (BITS_PER_LONG - (size & (BITS_PER_LONG - 1)));
		if (val)
			return idx * BITS_PER_LONG + __fls(val);
		size = idx * BITS_PER_LONG;
	}
	return size;
}

unsigned long _find_first_bit(const unsigned long *addr, unsigned long size)
{
	return _find_next_bit(addr, size, 0);
}

unsigned long _find_first_zero_bit(const unsigned long *addr, unsigned long size)
{
	return _find_next_zero_bit(addr, size, 0);
}

/* ---- bitmap helpers referenced out of line by linux/bitmap.h ---- */

unsigned int __bitmap_weight(const unsigned long *bitmap, unsigned int bits)
{
	unsigned int k, w = 0, lim = bits / BITS_PER_LONG;

	for (k = 0; k < lim; k++)
		w += hweight_long(bitmap[k]);
	if (bits % BITS_PER_LONG)
		w += hweight_long(bitmap[k] & BITMAP_LAST_WORD_MASK(bits));
	return w;
}

bool __bitmap_equal(const unsigned long *b1, const unsigned long *b2, unsigned int bits)
{
	unsigned int k, lim = bits / BITS_PER_LONG;

	for (k = 0; k < lim; ++k)
		if (b1[k] != b2[k])
			return false;
	if (bits % BITS_PER_LONG)
		if ((b1[k] ^ b2[k]) & BITMAP_LAST_WORD_MASK(bits))
			return false;
	return true;
}

bool __bitmap_and(unsigned long *dst, const unsigned long *b1, const unsigned long *b2, unsigned int bits)
{
	unsigned int k, lim = bits / BITS_PER_LONG;
	unsigned long result = 0;

	for (k = 0; k < lim; k++)
		result |= (dst[k] = b1[k] & b2[k]);
	if (bits % BITS_PER_LONG)
		result |= (dst[k] = b1[k] & b2[k] & BITMAP_LAST_WORD_MASK(bits));
	return result != 0;
}

void __bitmap_or(unsigned long *dst, const unsigned long *b1, const unsigned long *b2, unsigned int bits)
{
	unsigned int k, nr = BITS_TO_LONGS(bits);

	for (k = 0; k < nr; k++)
		dst[k] = b1[k] | b2[k];
}

bool __bitmap_intersects(const unsigned long *b1, const unsigned long *b2, unsigned int bits)
{
	unsigned int k, lim = bits / BITS_PER_LONG;

	for (k = 0; k < lim; ++k)
		if (b1[k] & b2[k])
			return true;
	if (bits % BITS_PER_LONG)
		if ((b1[k] & b2[k]) & BITMAP_LAST_WORD_MASK(bits))
			return true;
	return false;
}

bool __bitmap_subset(const unsigned long *b1, const unsigned long *b2, unsigned int bits)
{
	unsigned int k, lim = bits / BITS_PER_LONG;

	for (k = 0; k < lim; ++k)
		if (b1[k] & ~b2[k])
			return false;
	if (bits % BITS_PER_LONG)
		if ((b1[k] & ~b2[k]) & BITMAP_LAST_WORD_MASK(bits))
			return false;
	return true;
}

void __bitmap_set(unsigned long *map, unsigned int start, int len)
{
	while (len-- > 0)
		__set_bit(start++, map);
}

void __bitmap_clear(unsigned long *map, unsigned int start, int len)
{
	while (len-- > 0)
		__clear_bit(start++, map);
}

void __bitmap_complement(unsigned long *dst, const unsigned long *src, unsigned int bits)
{
	unsigned int k, lim = BITS_TO_LONGS(bits);

	for (k = 0; k < lim; ++k)
		dst[k] = ~src[k];
}

bool __bitmap_andnot(unsigned long *dst, const unsigned long *b1, const unsigned long *b2, unsigned int bits)
{
	unsigned int k, lim = bits / BITS_PER_LONG;
	unsigned long result = 0;

	for (k = 0; k < lim; k++)
		result |= (dst[k] = b1[k] & ~b2[k]);
	if (bits % BITS_PER_LONG)
		result |= (dst[k] = b1[k] & ~b2[k] & BITMAP_LAST_WORD_MASK(bits));
	return result != 0;
}

void __bitmap_xor(unsigned long *dst, const unsigned long *b1, const unsigned long *b2, unsigned int bits)
{
	unsigned int k, nr = BITS_TO_LONGS(bits);

	for (k = 0; k < nr; k++)
		dst[k] = b1[k] ^ b2[k];
}

/* a * b / c without 128-bit types: 64x64 multiply into hi:lo, then
 * restoring division of the 128-bit value by c (as lib/math/div64.c). */
u64 mul_u64_u64_div_u64(u64 a, u64 b, u64 c)
{
	u64 a_lo = (u32)a, a_hi = a >> 32, b_lo = (u32)b, b_hi = b >> 32;
	u64 p0 = a_lo * b_lo, p1 = a_lo * b_hi, p2 = a_hi * b_lo, p3 = a_hi * b_hi;
	u64 mid = (p0 >> 32) + (u32)p1 + (u32)p2;
	u64 lo = (mid << 32) | (u32)p0;
	u64 hi = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
	u64 q = 0, r = 0;
	int i;

	if (WARN_ON_ONCE(!c))
		return ~0ULL;
	if (!hi)
		return lo / c;
	for (i = 127; i >= 0; i--) {
		u64 bit = i >= 64 ? (hi >> (i - 64)) & 1 : (lo >> i) & 1;
		bool carry = r >> 63;

		r = (r << 1) | bit;
		if (carry || r >= c) {
			r -= c;
			if (i < 64)
				q |= 1ULL << i;
			/* quotient bits above 63 mean overflow: saturate */
			else
				return ~0ULL;
		}
	}
	return q;
}

unsigned long *bitmap_zalloc(unsigned int nbits, gfp_t flags)
{
	return kcalloc(BITS_TO_LONGS(nbits), sizeof(unsigned long), flags);
}

void bitmap_free(const unsigned long *bitmap)
{
	kfree(bitmap);
}

/* CRC-32 (IEEE 802.3), bitwise table built on first use */
static u32 crc32_le_tab[256], crc32_be_tab[256];
static bool crc32_tab_ready;

static void crc32_init_tables(void)
{
	u32 i, j, c;

	for (i = 0; i < 256; i++) {
		c = i;
		for (j = 0; j < 8; j++)
			c = (c >> 1) ^ (c & 1 ? 0xedb88320 : 0);
		crc32_le_tab[i] = c;
		c = i << 24;
		for (j = 0; j < 8; j++)
			c = (c << 1) ^ (c & 0x80000000 ? 0x04c11db7 : 0);
		crc32_be_tab[i] = c;
	}
	smp_wmb();
	WRITE_ONCE(crc32_tab_ready, true);
}

u32 crc32_le(u32 crc, const void *p, size_t len)
{
	const u8 *b = p;

	if (!READ_ONCE(crc32_tab_ready))
		crc32_init_tables();	/* idempotent: racing callers write the same values */
	while (len--)
		crc = (crc >> 8) ^ crc32_le_tab[(crc ^ *b++) & 0xff];
	return crc;
}

u32 crc32_be(u32 crc, const void *p, size_t len)
{
	const u8 *b = p;

	if (!READ_ONCE(crc32_tab_ready))
		crc32_init_tables();
	while (len--)
		crc = (crc << 8) ^ crc32_be_tab[((crc >> 24) ^ *b++) & 0xff];
	return crc;
}
