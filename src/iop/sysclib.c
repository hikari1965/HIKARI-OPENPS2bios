// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - C library functions the IOP exports to modules (sysclib).
// Standard C behaviour; the character classes use the classic BSD ctype
// bits (upper 0x01, lower 0x02, digit 0x04, space 0x08, punct 0x10,
// control 0x20, hex digit 0x40, blank 0x80). memcpy, memset and strlen
// are in src/common/libc.c.

#include <hikari/iop_printf.h>
#include <hikari/libc.h>

#define CT_U 0x01
#define CT_L 0x02
#define CT_N 0x04
#define CT_S 0x08
#define CT_P 0x10
#define CT_C 0x20
#define CT_X 0x40
#define CT_B 0x80

static u8 ctype[256];

static void ctype_init(void)
{
	if (ctype['A'])
		return;
	for (int c = 0; c < 128; c++) {
		u8 f = 0;
		if (c < 32 || c == 127)
			f |= CT_C;
		if (c == ' ' || (c >= 9 && c <= 13))
			f |= CT_S;
		if (c == ' ')
			f |= CT_B;
		if (c >= 'A' && c <= 'Z')
			f |= CT_U;
		if (c >= 'a' && c <= 'z')
			f |= CT_L;
		if (c >= '0' && c <= '9')
			f |= CT_N;
		if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))
			f |= CT_X;
		if (c > 32 && c < 127 && !(f & (CT_U | CT_L | CT_N)))
			f |= CT_P;
		ctype[c] = f;
	}
}

char look_ctype_table(char c)
{
	ctype_init();
	return (char)ctype[(u8)c];
}

void *get_ctype_table(void)
{
	ctype_init();
	return ctype;
}

int _toupper(int c)
{
	return (c >= 'a' && c <= 'z') ? c - 32 : c;
}

int _tolower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

void *memchr(const void *s, int c, size_t n)
{
	const u8 *p = s;
	for (; n; n--, p++)
		if (*p == (u8)c)
			return (void *)p;
	return 0;
}

int memcmp(const void *a, const void *b, size_t n)
{
	const u8 *x = a, *y = b;
	for (; n; n--, x++, y++)
		if (*x != *y)
			return *x - *y;
	return 0;
}

void *memmove(void *dst, const void *src, size_t n)
{
	u8 *d = dst;
	const u8 *s = src;
	if (d < s) {
		while (n--)
			*d++ = *s++;
	} else if (d > s) {
		d += n;
		s += n;
		while (n--)
			*--d = *--s;
	}
	return dst;
}

int bcmp(const void *a, const void *b, size_t n)
{
	return memcmp(a, b, n);
}

void bcopy(const void *src, void *dst, size_t n)
{
	memmove(dst, src, n);
}

void bzero(void *p, size_t n)
{
	memset(p, 0, n);
}

char *strcpy(char *dst, const char *src)
{
	char *d = dst;
	while ((*d++ = *src++))
		;
	return dst;
}

char *strncpy(char *dst, const char *src, size_t n)
{
	size_t i = 0;
	for (; i < n && src[i]; i++)
		dst[i] = src[i];
	for (; i < n; i++)
		dst[i] = 0;
	return dst;
}

char *strcat(char *dst, const char *src)
{
	strcpy(dst + strlen(dst), src);
	return dst;
}

char *strncat(char *dst, const char *src, size_t n)
{
	char *d = dst + strlen(dst);
	while (n-- && *src)
		*d++ = *src++;
	*d = 0;
	return dst;
}

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return (u8)*a - (u8)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
	for (; n; n--, a++, b++) {
		if (*a != *b)
			return (u8)*a - (u8)*b;
		if (!*a)
			break;
	}
	return 0;
}

char *strchr(const char *s, int c)
{
	for (;; s++) {
		if (*s == (char)c)
			return (char *)s;
		if (!*s)
			return 0;
	}
}

char *strrchr(const char *s, int c)
{
	const char *last = 0;
	for (;; s++) {
		if (*s == (char)c)
			last = s;
		if (!*s)
			return (char *)last;
	}
}

char *strstr(const char *h, const char *n)
{
	size_t len = strlen(n);
	for (; *h; h++)
		if (!strncmp(h, n, len))
			return (char *)h;
	return len ? 0 : (char *)h;
}

size_t strspn(const char *s, const char *accept)
{
	size_t n = 0;
	while (s[n] && strchr(accept, s[n]))
		n++;
	return n;
}

size_t strcspn(const char *s, const char *reject)
{
	size_t n = 0;
	while (s[n] && !strchr(reject, s[n]))
		n++;
	return n;
}

char *strpbrk(const char *s, const char *accept)
{
	s += strcspn(s, accept);
	return *s ? (char *)s : 0;
}

unsigned long strtoul(const char *s, char **end, int base)
{
	const char *p = s;
	while (*p == ' ' || (*p >= 9 && *p <= 13))
		p++;
	int neg = 0;
	if (*p == '+' || *p == '-')
		neg = *p++ == '-';
	if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
		p += 2;
		base = 16;
	} else if (base == 0) {
		base = *p == '0' ? 8 : 10;
	}
	unsigned long v = 0;
	const char *start = p;
	for (;; p++) {
		int d;
		if (*p >= '0' && *p <= '9')
			d = *p - '0';
		else if (*p >= 'a' && *p <= 'z')
			d = *p - 'a' + 10;
		else if (*p >= 'A' && *p <= 'Z')
			d = *p - 'A' + 10;
		else
			break;
		if (d >= base)
			break;
		v = v * (unsigned long)base + (unsigned long)d;
	}
	if (end)
		*end = (char *)(p == start ? s : p);
	return neg ? (unsigned long)-(long)v : v;
}

long strtol(const char *s, char **end, int base)
{
	return (long)strtoul(s, end, base);
}
