/*
 * vsnprintf with the GNU/Linux format dialect, including the %p
 * extensions used by iwlwifi/mac80211/cfg80211 (%pM, %pU, %pV, %ph,
 * %pI4, %pI6, %pa, %pad, %pe, %pS...), plus printk and friends.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/ctype.h>
#include <linux/hex.h>
#include <linux/device.h>
#include <linux/ratelimit.h>
#include <linux/errno.h>
#include <linux/seq_file.h>
#include <lkpi/os.h>

struct fmt_out {
	char	*buf;
	size_t	size;
	size_t	pos;		/* chars that would have been written */
};

static void out_c(struct fmt_out *o, char c)
{
	if (o->pos + 1 < o->size)
		o->buf[o->pos] = c;
	o->pos++;
}

static void out_s(struct fmt_out *o, const char *s, int len)
{
	while (len-- > 0)
		out_c(o, *s++);
}

#define F_LEFT	0x01
#define F_PLUS	0x02
#define F_SPACE	0x04
#define F_ALT	0x08
#define F_ZERO	0x10
#define F_UPPER	0x20
#define F_SIGN	0x40

struct spec {
	int flags;
	int width;	/* -1: none */
	int prec;	/* -1: none */
	int base;
};

static void out_pad(struct fmt_out *o, char c, int n)
{
	while (n-- > 0)
		out_c(o, c);
}

static void out_str(struct fmt_out *o, const char *s, const struct spec *sp)
{
	int len;

	if (!s)
		s = "(null)";
	len = sp->prec >= 0 ? (int)strnlen(s, sp->prec) : (int)strlen(s);
	if (!(sp->flags & F_LEFT))
		out_pad(o, ' ', sp->width - len);
	out_s(o, s, len);
	if (sp->flags & F_LEFT)
		out_pad(o, ' ', sp->width - len);
}

static void out_num(struct fmt_out *o, unsigned long long num, struct spec sp)
{
	const char *digits = (sp.flags & F_UPPER) ? "0123456789ABCDEF" : "0123456789abcdef";
	char tmp[24], sign = 0;
	int i = 0, len, zeros, prefix = 0;

	if (sp.flags & F_SIGN) {
		if ((long long)num < 0) {
			sign = '-';
			num = -(long long)num;
		} else if (sp.flags & F_PLUS) {
			sign = '+';
		} else if (sp.flags & F_SPACE) {
			sign = ' ';
		}
	}
	if (num == 0 && sp.prec != 0)
		tmp[i++] = '0';
	while (num) {
		tmp[i++] = digits[num % sp.base];
		num /= sp.base;
	}
	if ((sp.flags & F_ALT) && sp.base == 16)
		prefix = 2;
	else if ((sp.flags & F_ALT) && sp.base == 8 && tmp[i - 1] != '0')
		prefix = 1;
	zeros = sp.prec > i ? sp.prec - i : 0;
	len = i + zeros + prefix + (sign ? 1 : 0);
	if ((sp.flags & F_ZERO) && !(sp.flags & F_LEFT) && sp.prec < 0 && sp.width > len) {
		zeros += sp.width - len;
		len = sp.width;
	}
	if (!(sp.flags & F_LEFT))
		out_pad(o, ' ', sp.width - len);
	if (sign)
		out_c(o, sign);
	if (prefix) {
		out_c(o, '0');
		if (prefix == 2)
			out_c(o, (sp.flags & F_UPPER) ? 'X' : 'x');
	}
	out_pad(o, '0', zeros);
	while (i--)
		out_c(o, tmp[i]);
	if (sp.flags & F_LEFT)
		out_pad(o, ' ', sp.width - len);
}

static void out_hexbytes(struct fmt_out *o, const u8 *p, int n, char sep)
{
	int i;

	for (i = 0; i < n; i++) {
		if (i && sep)
			out_c(o, sep);
		out_c(o, hex_asc_hi(p[i]));
		out_c(o, hex_asc_lo(p[i]));
	}
}

static const char *lkpi_errname(int err)
{
	switch (err) {
	case EPERM: return "EPERM";
	case ENOENT: return "ENOENT";
	case EIO: return "EIO";
	case ENXIO: return "ENXIO";
	case E2BIG: return "E2BIG";
	case EAGAIN: return "EAGAIN";
	case ENOMEM: return "ENOMEM";
	case EFAULT: return "EFAULT";
	case EBUSY: return "EBUSY";
	case EEXIST: return "EEXIST";
	case ENODEV: return "ENODEV";
	case EINVAL: return "EINVAL";
	case ENOSPC: return "ENOSPC";
	case ERANGE: return "ERANGE";
	case ENODATA: return "ENODATA";
	case ETIMEDOUT: return "ETIMEDOUT";
	case EOPNOTSUPP: return "EOPNOTSUPP";
	case ENOTSUPP: return "ENOTSUPP";
	case EALREADY: return "EALREADY";
	case EINPROGRESS: return "EINPROGRESS";
	case ERFKILL: return "ERFKILL";
	case ENOLINK: return "ENOLINK";
	case ECANCELED: return "ECANCELED";
	case EPROBE_DEFER: return "EPROBE_DEFER";
	default: return NULL;
	}
}

static int lkpi_vformat(struct fmt_out *o, const char *fmt, va_list args);

/* %p extensions; returns pointer to the char after the extension */
static const char *out_pointer(struct fmt_out *o, const char *fmt, const void *ptr,
			       struct spec sp)
{
	const u8 *b = ptr;
	char c = *fmt;

	switch (c) {
	case 'M':
	case 'm': {			/* MAC address; %pMR reversed */
		bool rev = fmt[1] == 'R';
		u8 a[6];
		int i;

		if (!ptr) {
			out_s(o, "(null)", 6);
			return fmt + 1 + rev;
		}
		for (i = 0; i < 6; i++)
			a[i] = rev ? b[5 - i] : b[i];
		out_hexbytes(o, a, 6, c == 'M' ? ':' : 0);
		return fmt + 1 + rev;
	}
	case 'U': {			/* UUID/GUID: b/B = big endian, l/L = little */
		static const u8 be[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
		static const u8 le[16] = {3,2,1,0,5,4,7,6,8,9,10,11,12,13,14,15};
		char v = fmt[1];
		const u8 *idx = (v == 'l' || v == 'L') ? le : be;
		int i;

		for (i = 0; i < 16; i++) {
			u8 x = b[idx[i]];
			char hi = hex_asc_hi(x), lo = hex_asc_lo(x);

			if (v == 'B' || v == 'L') {
				hi = toupper(hi);
				lo = toupper(lo);
			}
			out_c(o, hi);
			out_c(o, lo);
			if (i == 3 || i == 5 || i == 7 || i == 9)
				out_c(o, '-');
		}
		return fmt + 1 + (v == 'b' || v == 'B' || v == 'l' || v == 'L');
	}
	case 'V': {			/* nested format */
		const struct va_format *vaf = ptr;
		va_list va;

		va_copy(va, *vaf->va);
		lkpi_vformat(o, vaf->fmt, va);
		va_end(va);
		return fmt + 1;
	}
	case 'h': {			/* hex buffer, width = length */
		char sep = ' ';
		int n = sp.width > 0 ? min(sp.width, 64) : 1;

		if (fmt[1] == 'C')
			sep = ':';
		else if (fmt[1] == 'D')
			sep = '-';
		else if (fmt[1] == 'N')
			sep = 0;
		if (!ptr) {
			out_s(o, "(null)", 6);
		} else {
			out_hexbytes(o, b, n, sep);
		}
		return fmt + 1 + (fmt[1] == 'C' || fmt[1] == 'D' || fmt[1] == 'N');
	}
	case 'I':
	case 'i':
		if (fmt[1] == '4') {
			struct spec d = { 0, -1, -1, 10 };
			int i;

			for (i = 0; i < 4; i++) {
				if (i)
					out_c(o, '.');
				out_num(o, b[i], d);
			}
			return fmt + 2;
		}
		if (fmt[1] == '6') {
			int i;

			for (i = 0; i < 16; i += 2) {
				if (i)
					out_c(o, ':');
				out_hexbytes(o, b + i, 2, 0);
			}
			return fmt + 2 + (fmt[2] == 'c');
		}
		break;
	case 'a': {			/* %pa / %pad / %pap: phys or dma addr by reference */
		const u64 *v = ptr;
		struct spec h = { F_ALT | F_ZERO, 18, -1, 16 };

		out_num(o, v ? *v : 0, h);
		return fmt + 1 + (fmt[1] == 'd' || fmt[1] == 'p');
	}
	case 'e': {			/* error pointer */
		long err = (long)ptr;
		const char *n = lkpi_errname(-err);

		if (n) {
			out_c(o, '-');
			out_s(o, n, strlen(n));
		} else {
			struct spec d = { F_SIGN, -1, -1, 10 };

			out_num(o, err, d);
		}
		return fmt + 1;
	}
	case 's': case 'S': case 'B': case 'F': case 'f':
	case 'K': case 'x': case 'k': case 'X': case 'r': case 'R': case 'E': case 'g': case 'n':
		/* no symbol table / no pointer hashing: print the raw value */
		fmt++;
		break;
	default:
		break;
	}
	if (!ptr) {
		out_s(o, "(null)", 6);
	} else {
		struct spec h = { F_ALT | F_ZERO, 10, -1, 16 };

		out_num(o, (unsigned long)ptr, h);
	}
	return fmt;
}

static int lkpi_vformat(struct fmt_out *o, const char *fmt, va_list args)
{
	while (*fmt) {
		struct spec sp = { 0, -1, -1, 10 };
		int qual = 0;		/* 'H' hh, 'h', 'l', 'L' ll, 'z', 't', 'j' */

		if (*fmt != '%') {
			out_c(o, *fmt++);
			continue;
		}
		fmt++;
		/* flags */
		for (;; fmt++) {
			if (*fmt == '-') sp.flags |= F_LEFT;
			else if (*fmt == '+') sp.flags |= F_PLUS;
			else if (*fmt == ' ') sp.flags |= F_SPACE;
			else if (*fmt == '#') sp.flags |= F_ALT;
			else if (*fmt == '0') sp.flags |= F_ZERO;
			else break;
		}
		/* width */
		if (*fmt == '*') {
			sp.width = va_arg(args, int);
			if (sp.width < 0) {
				sp.flags |= F_LEFT;
				sp.width = -sp.width;
			}
			fmt++;
		} else if (isdigit(*fmt)) {
			sp.width = 0;
			while (isdigit(*fmt))
				sp.width = sp.width * 10 + (*fmt++ - '0');
		}
		/* precision */
		if (*fmt == '.') {
			fmt++;
			if (*fmt == '*') {
				sp.prec = va_arg(args, int);
				fmt++;
			} else {
				sp.prec = 0;
				while (isdigit(*fmt))
					sp.prec = sp.prec * 10 + (*fmt++ - '0');
			}
			if (sp.prec < 0)
				sp.prec = -1;
		}
		/* length */
		if (*fmt == 'h') {
			qual = 'h';
			if (*++fmt == 'h') { qual = 'H'; fmt++; }
		} else if (*fmt == 'l') {
			qual = 'l';
			if (*++fmt == 'l') { qual = 'L'; fmt++; }
		} else if (*fmt == 'z' || *fmt == 'Z' || *fmt == 't' || *fmt == 'j' || *fmt == 'L' || *fmt == 'q') {
			qual = (*fmt == 'j' || *fmt == 'L' || *fmt == 'q') ? 'L' : 'z';
			fmt++;
		}

		switch (*fmt) {
		case 'c':
			if (!(sp.flags & F_LEFT))
				out_pad(o, ' ', sp.width - 1);
			out_c(o, (char)va_arg(args, int));
			if (sp.flags & F_LEFT)
				out_pad(o, ' ', sp.width - 1);
			fmt++;
			continue;
		case 's':
			out_str(o, va_arg(args, const char *), &sp);
			fmt++;
			continue;
		case 'p':
			fmt = out_pointer(o, fmt + 1, va_arg(args, void *), sp);
			continue;
		case '%':
			out_c(o, '%');
			fmt++;
			continue;
		case 'n':		/* never supported in kernel */
			(void)va_arg(args, void *);
			fmt++;
			continue;
		case 'o':
			sp.base = 8;
			break;
		case 'X':
			sp.flags |= F_UPPER;
			/* fallthrough */
		case 'x':
			sp.base = 16;
			break;
		case 'd':
		case 'i':
			sp.flags |= F_SIGN;
			break;
		case 'u':
			break;
		default:
			/* unknown conversion: print it literally */
			out_c(o, '%');
			if (*fmt)
				out_c(o, *fmt++);
			continue;
		}
		fmt++;
		{
			unsigned long long num;

			if (qual == 'L')
				num = va_arg(args, unsigned long long);
			else if (qual == 'l' || qual == 'z')
				num = (sp.flags & F_SIGN) ? (unsigned long long)(long long)va_arg(args, long)
							  : va_arg(args, unsigned long);
			else if (sp.flags & F_SIGN) {
				int v = va_arg(args, int);

				num = (unsigned long long)(long long)(qual == 'H' ? (signed char)v :
								      qual == 'h' ? (short)v : v);
			} else {
				unsigned int v = va_arg(args, unsigned int);

				num = qual == 'H' ? (u8)v : qual == 'h' ? (u16)v : v;
			}
			out_num(o, num, sp);
		}
	}
	return o->pos;
}

int vsnprintf(char *buf, size_t size, const char *fmt, va_list args)
{
	struct fmt_out o = { buf, size, 0 };

	lkpi_vformat(&o, fmt, args);
	if (size)
		buf[o.pos < size ? o.pos : size - 1] = 0;
	return o.pos;
}

int vscnprintf(char *buf, size_t size, const char *fmt, va_list args)
{
	int i = vsnprintf(buf, size, fmt, args);

	if (likely((size_t)i < size))
		return i;
	return size ? size - 1 : 0;
}

int snprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list args;
	int i;

	va_start(args, fmt);
	i = vsnprintf(buf, size, fmt, args);
	va_end(args);
	return i;
}

int scnprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list args;
	int i;

	va_start(args, fmt);
	i = vscnprintf(buf, size, fmt, args);
	va_end(args);
	return i;
}

int vsprintf(char *buf, const char *fmt, va_list args)
{
	return vsnprintf(buf, INT_MAX, fmt, args);
}

int sprintf(char *buf, const char *fmt, ...)
{
	va_list args;
	int i;

	va_start(args, fmt);
	i = vsnprintf(buf, INT_MAX, fmt, args);
	va_end(args);
	return i;
}

char *kvasprintf(gfp_t gfp, const char *fmt, va_list ap)
{
	va_list aq;
	int len;
	char *p;

	va_copy(aq, ap);
	len = vsnprintf(NULL, 0, fmt, aq);
	va_end(aq);
	p = kmalloc(len + 1, gfp);
	if (p)
		vsnprintf(p, len + 1, fmt, ap);
	return p;
}

char *kasprintf(gfp_t gfp, const char *fmt, ...)
{
	va_list ap;
	char *p;

	va_start(ap, fmt);
	p = kvasprintf(gfp, fmt, ap);
	va_end(ap);
	return p;
}

const char *kvasprintf_const(gfp_t gfp, const char *fmt, va_list ap)
{
	return kvasprintf(gfp, fmt, ap);
}

int vsscanf(const char *buf, const char *fmt, va_list args)
{
	/* Only what wireless code needs: %d %u %x %hhx %s, literal matching. */
	const char *s = buf;
	int n = 0;

	while (*fmt && *s) {
		if (isspace(*fmt)) {
			fmt = skip_spaces(fmt);
			s = skip_spaces(s);
			continue;
		}
		if (*fmt != '%') {
			if (*fmt++ != *s++)
				break;
			continue;
		}
		fmt++;
		{
			int h = 0, l = 0, base = 10, sign = 0;
			char *end;

			while (*fmt == 'h') { h++; fmt++; }
			while (*fmt == 'l') { l++; fmt++; }
			switch (*fmt++) {
			case 'x': base = 16; break;
			case 'o': base = 8; break;
			case 'd': case 'i': sign = 1; break;
			case 'u': break;
			case 's': {
				char *d = va_arg(args, char *);

				while (*s && !isspace(*s))
					*d++ = *s++;
				*d = 0;
				n++;
				continue;
			}
			default:
				return n;
			}
			{
				unsigned long long v = sign ? (unsigned long long)simple_strtoll(s, &end, base)
							    : simple_strtoull(s, &end, base);

				if (end == s)
					return n;
				s = end;
				if (h == 2)
					*va_arg(args, u8 *) = v;
				else if (h == 1)
					*va_arg(args, u16 *) = v;
				else if (l >= 2)
					*va_arg(args, u64 *) = v;
				else
					*va_arg(args, u32 *) = v;
				n++;
			}
		}
	}
	return n;
}

int sscanf(const char *buf, const char *fmt, ...)
{
	va_list args;
	int i;

	va_start(args, fmt);
	i = vsscanf(buf, fmt, args);
	va_end(args);
	return i;
}

/* ------------------------------------------------------------------ */
/* printk                                                              */

#define LKPI_LINE_MAX 512

static int lkpi_printk_level(const char **fmt)
{
	int level = 6;	/* KERN_INFO-ish default */

	while ((*fmt)[0] == KERN_SOH_ASCII && (*fmt)[1]) {
		char c = (*fmt)[1];

		if (c >= '0' && c <= '7')
			level = c - '0';
		*fmt += 2;
	}
	return level;
}

int vprintk(const char *fmt, va_list args)
{
	char line[LKPI_LINE_MAX];
	const char *text = line;
	int n = vscnprintf(line, sizeof(line), fmt, args);
	int level;

	/* the level may come from an argument (e.g. print_hex_dump's
	 * "%s%s" with KERN_ERR), so parse it from the formatted text */
	level = lkpi_printk_level(&text);
	lkpi_os_print(level, text);
	return n;
}

int _printk(const char *fmt, ...)
{
	va_list args;
	int r;

	va_start(args, fmt);
	r = vprintk(fmt, args);
	va_end(args);
	return r;
}

void _dev_printk(const char *level, const struct device *dev, const char *fmt, ...)
{
	char line[LKPI_LINE_MAX];
	struct va_format vaf;
	va_list args;
	int lvl = lkpi_printk_level(&level);

	va_start(args, fmt);
	vaf.fmt = fmt;
	vaf.va = &args;
	scnprintf(line, sizeof(line), "%s: %pV", dev ? dev_name(dev) : "(NULL device)", &vaf);
	va_end(args);
	lkpi_os_print(lvl, line);
}

int ___ratelimit(struct ratelimit_state *rs, const char *func)
{
	unsigned long now = jiffies;

	(void)func;
	if (!rs->interval)
		return 1;
	if (!rs->begin || time_after(now, rs->begin + rs->interval)) {
		rs->begin = now;
		rs->printed = 0;
	}
	if (rs->burst && rs->burst > rs->printed) {
		rs->printed++;
		return 1;
	}
	rs->missed++;
	return 0;
}

int printk_ratelimit(void)
{
	static DEFINE_RATELIMIT_STATE(rs, DEFAULT_RATELIMIT_INTERVAL, DEFAULT_RATELIMIT_BURST);

	return __ratelimit(&rs);
}

int hex_dump_to_buffer(const void *buf, size_t len, int rowsize, int groupsize,
		       char *linebuf, size_t linebuflen, bool ascii)
{
	const u8 *ptr = buf;
	size_t i;
	int lx = 0;

	if (rowsize != 16 && rowsize != 32)
		rowsize = 16;
	if (len > (size_t)rowsize)
		len = rowsize;
	(void)groupsize;	/* always bytes */
	if (!linebuflen)
		return 0;
	linebuf[0] = 0;
	for (i = 0; i < len; i++)
		lx += scnprintf(linebuf + lx, linebuflen - lx, "%s%02x", i ? " " : "", ptr[i]);
	if (ascii) {
		lx += scnprintf(linebuf + lx, linebuflen - lx, "  ");
		for (i = 0; i < len; i++)
			lx += scnprintf(linebuf + lx, linebuflen - lx, "%c",
					isprint(ptr[i]) ? ptr[i] : '.');
	}
	return lx;
}

void print_hex_dump(const char *level, const char *prefix_str, int prefix_type,
		    int rowsize, int groupsize, const void *buf, size_t len, bool ascii)
{
	const u8 *ptr = buf;
	size_t i, linelen, remaining = len;
	char linebuf[32 * 3 + 2 + 32 + 1];

	if (rowsize != 16 && rowsize != 32)
		rowsize = 16;
	for (i = 0; i < len; i += rowsize) {
		linelen = min(remaining, (size_t)rowsize);
		remaining -= rowsize;
		hex_dump_to_buffer(ptr + i, linelen, rowsize, groupsize,
				   linebuf, sizeof(linebuf), ascii);
		switch (prefix_type) {
		case DUMP_PREFIX_ADDRESS:
			printk("%s%s%p: %s\n", level, prefix_str, ptr + i, linebuf);
			break;
		case DUMP_PREFIX_OFFSET:
			printk("%s%s%.8zx: %s\n", level, prefix_str, i, linebuf);
			break;
		default:
			printk("%s%s%s\n", level, prefix_str, linebuf);
			break;
		}
	}
}

void seq_printf(struct seq_file *m, const char *fmt, ...)
{
	(void)m; (void)fmt;
}

void lkpi_bug(const char *file, int line)
{
	lkpi_os_bugcheck(file, line);
}

void lkpi_warn(const char *file, int line)
{
	printk(KERN_WARNING "WARNING at %s:%d\n", file, line);
}

void lkpi_panic(const char *fmt, ...)
{
	va_list args;

	va_start(args, fmt);
	vprintk(fmt, args);
	va_end(args);
	lkpi_os_bugcheck(__FILE__, __LINE__);
}
