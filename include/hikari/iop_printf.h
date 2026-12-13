// SPDX-License-Identifier: GPL-3.0-or-later
// HIKARI BIOS - IOP formatted output and C string library (src/iop/printf.c,
// src/iop/sysclib.c). Names and arguments follow the IOP's stdio and
// sysclib libraries (ps2sdk headers), for export to modules.
#ifndef HIKARI_IOP_PRINTF_H
#define HIKARI_IOP_PRINTF_H

#include <stdarg.h>
#include <hikari/types.h>

int hb_vformat(void (*put)(void *, char), void *ctx, const char *fmt, va_list ap);
int printf(const char *fmt, ...);
int vprintf(const char *fmt, va_list ap);
int Kprintf(const char *fmt, ...);
int sprintf(char *buf, const char *fmt, ...);
int vsprintf(char *buf, const char *fmt, va_list ap);
int putchar(int c);
int puts(const char *s);

// sysclib
char look_ctype_table(char c);
void *get_ctype_table(void);
int _toupper(int c);
int _tolower(int c);
void *memchr(const void *s, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);
void *memmove(void *dst, const void *src, size_t n);
int bcmp(const void *a, const void *b, size_t n);
void bcopy(const void *src, void *dst, size_t n);
void bzero(void *p, size_t n);
char *strcat(char *dst, const char *src);
char *strncat(char *dst, const char *src, size_t n);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, size_t n);
char *strcpy(char *dst, const char *src);
char *strncpy(char *dst, const char *src, size_t n);
char *strstr(const char *h, const char *n);
size_t strspn(const char *s, const char *accept);
size_t strcspn(const char *s, const char *reject);
char *strpbrk(const char *s, const char *accept);
long strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);

#endif
