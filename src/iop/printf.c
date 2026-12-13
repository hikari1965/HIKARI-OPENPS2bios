// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP formatted output: printf (stdio), Kprintf (sysmem),
// sprintf / vsprintf (sysclib). Our own small formatter: %d %i %u %x %X
// %o %p %s %c %%, flags '-' '0' ' ' '+' '#', width and precision (also
// '*'), and the length modifiers h, l, ll (64-bit values printed from
// their low word), z.

#include <hikari/iop.h>
#include <hikari/iop_printf.h>

typedef struct {
	void (*put)(void *ctx, char c);
	void *ctx;
	int count;
} out_t;

static void emit(out_t *o, char c)
{
	o->put(o->ctx, c);
	o->count++;
}

static void pad(out_t *o, char c, int n)
{
	while (n-- > 0)
		emit(o, c);
}

int hb_vformat(void (*put)(void *, char), void *ctx, const char *fmt, va_list ap)
{
	out_t o = { put, ctx, 0 };
	for (; *fmt; fmt++) {
		if (*fmt != '%') {
			emit(&o, *fmt);
			continue;
		}
		int left = 0, zero = 0, plus = 0, space = 0, alt = 0, width = 0, prec = -1, lng = 0;
		for (;;) {
			char f = *++fmt;
			if (f == '-')
				left = 1;
			else if (f == '0')
				zero = 1;
			else if (f == '+')
				plus = 1;
			else if (f == ' ')
				space = 1;
			else if (f == '#')
				alt = 1;
			else
				break;
		}
		if (*fmt == '*') {
			width = va_arg(ap, int);
			if (width < 0) {
				left = 1;
				width = -width;
			}
			fmt++;
		} else {
			while (*fmt >= '0' && *fmt <= '9')
				width = width * 10 + (*fmt++ - '0');
		}
		if (*fmt == '.') {
			prec = 0;
			fmt++;
			if (*fmt == '*') {
				prec = va_arg(ap, int);
				fmt++;
			} else {
				while (*fmt >= '0' && *fmt <= '9')
					prec = prec * 10 + (*fmt++ - '0');
			}
		}
		while (*fmt == 'h' || *fmt == 'l' || *fmt == 'z' || *fmt == 'j' || *fmt == 't') {
			if (*fmt == 'l')
				lng++;
			fmt++;
		}
		char c = *fmt;
		if (!c)
			break;
		if (c == 'c') {
			if (!left)
				pad(&o, ' ', width - 1);
			emit(&o, (char)va_arg(ap, int));
			if (left)
				pad(&o, ' ', width - 1);
			continue;
		}
		if (c == 's') {
			const char *s = va_arg(ap, const char *);
			if (!s)
				s = "(null)";
			int len = 0;
			while (s[len] && (prec < 0 || len < prec))
				len++;
			if (!left)
				pad(&o, ' ', width - len);
			for (int i = 0; i < len; i++)
				emit(&o, s[i]);
			if (left)
				pad(&o, ' ', width - len);
			continue;
		}
		if (c == '%') {
			emit(&o, '%');
			continue;
		}
		u32 base = 10, v;
		int neg = 0, upper = 0;
		const char *prefix = "";
		if (c == 'd' || c == 'i') {
			s32 sv = (lng >= 2) ? (s32)va_arg(ap, s64) : va_arg(ap, s32);
			if (sv < 0) {
				neg = 1;
				v = (u32)-sv;
			} else {
				v = (u32)sv;
			}
		} else if (c == 'u' || c == 'x' || c == 'X' || c == 'o' || c == 'p') {
			v = (lng >= 2) ? (u32)va_arg(ap, u64) : va_arg(ap, u32);
			if (c == 'x' || c == 'X' || c == 'p') {
				base = 16;
				upper = c == 'X';
				if ((alt && v) || c == 'p')
					prefix = upper ? "0X" : "0x";
			} else if (c == 'o') {
				base = 8;
				if (alt)
					prefix = "0";
			}
		} else {
			emit(&o, '%');
			emit(&o, c);
			continue;
		}
		char digits[12];
		int n = 0;
		do {
			u32 d = v % base;
			digits[n++] = (char)(d < 10 ? '0' + d : (upper ? 'A' : 'a') + d - 10);
			v /= base;
		} while (v);
		if (prec == 0 && n == 1 && digits[0] == '0')
			n = 0;
		int zeros = prec > n ? prec - n : 0;
		char sign = neg ? '-' : plus ? '+' : space ? ' ' : 0;
		int plen = 0;
		while (prefix[plen])
			plen++;
		int total = n + zeros + plen + (sign ? 1 : 0);
		if (zero && !left && prec < 0) {
			zeros += width > total ? width - total : 0;
			total = width > total ? width : total;
		}
		if (!left)
			pad(&o, ' ', width - total);
		if (sign)
			emit(&o, sign);
		for (int i = 0; i < plen; i++)
			emit(&o, prefix[i]);
		pad(&o, '0', zeros);
		while (n)
			emit(&o, digits[--n]);
		if (left)
			pad(&o, ' ', width - total);
	}
	return o.count;
}

static void put_tty(void *ctx, char c)
{
	(void)ctx;
	iop_putc(c);
}

static void put_buf(void *ctx, char c)
{
	char **p = ctx;
	*(*p)++ = c;
}

int vprintf(const char *fmt, va_list ap)
{
	return hb_vformat(put_tty, 0, fmt, ap);
}

int printf(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = vprintf(fmt, ap);
	va_end(ap);
	return n;
}

int Kprintf(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = vprintf(fmt, ap);
	va_end(ap);
	return n;
}

int vsprintf(char *buf, const char *fmt, va_list ap)
{
	char *p = buf;
	int n = hb_vformat(put_buf, &p, fmt, ap);
	*p = 0;
	return n;
}

int sprintf(char *buf, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = vsprintf(buf, fmt, ap);
	va_end(ap);
	return n;
}

int putchar(int c)
{
	iop_putc((char)c);
	return c;
}

int puts(const char *s)
{
	iop_puts(s);
	iop_putc('\n');
	return 0;
}
