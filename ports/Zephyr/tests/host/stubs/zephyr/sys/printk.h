#ifndef ZEPHYR_SYS_PRINTK_H_STUB
#define ZEPHYR_SYS_PRINTK_H_STUB

#include <stdarg.h>
#include <stddef.h>

int vsnprintk(char *buf, size_t size, const char *fmt, va_list ap);
void printk(const char *fmt, ...);

#endif
