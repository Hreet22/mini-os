#include "kernel.h"

#define UART0_DR (*(volatile uint32_t *)0x4000C000)
#define UART0_FR (*(volatile uint32_t *)0x4000C018)

void *memset(void *d, int c, size_t n) { uint8_t *p = d; while (n--) *p++ = (uint8_t)c; return d; }
void *memcpy(void *d, const void *s, size_t n)
{ uint8_t *p = d; const uint8_t *q = s; while (n--) *p++ = *q++; return d; }

static void uart_putc(char c)
{
    while (UART0_FR & (1u << 5)) { }          /* TXFF */
    UART0_DR = (uint8_t)c;
}

void uart_write(const char *s, uint32_t n)
{
    while (n--) { if (*s == '\n') uart_putc('\r'); uart_putc(*s++); }
}

/* Minimal printf engine: %c %s %d %u %x %% with '-', '0' and width. */
int vformat(char *out, int n, const char *fmt, va_list ap)
{
    int len = 0;
#define PUT(ch) do { if (len < n - 1) out[len] = (ch); len++; } while (0)
    for (; *fmt; fmt++) {
        if (*fmt != '%') { PUT(*fmt); continue; }
        fmt++;
        int left = 0, zero = 0, width = 0;
        if (*fmt == '-') { left = 1; fmt++; }
        if (*fmt == '0') { zero = 1; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
        char tmp[12]; const char *s = tmp; int sl = 0;
        switch (*fmt) {
        case 'c': tmp[0] = (char)va_arg(ap, int); sl = 1; break;
        case 's': s = va_arg(ap, const char *); if (!s) s = "(null)"; while (s[sl]) sl++; break;
        case '%': tmp[0] = '%'; sl = 1; break;
        case 'd': case 'u': case 'x': {
            uint32_t v; int neg = 0;
            if (*fmt == 'd') { int32_t i = va_arg(ap, int32_t); if (i < 0) { neg = 1; v = (uint32_t)(-i); } else v = (uint32_t)i; }
            else v = va_arg(ap, uint32_t);
            uint32_t base = (*fmt == 'x') ? 16 : 10;
            char rev[12]; int r = 0;
            do { rev[r++] = "0123456789abcdef"[v % base]; v /= base; } while (v);
            if (neg) tmp[sl++] = '-';
            while (r) tmp[sl++] = rev[--r];
            break; }
        default: tmp[0] = *fmt; sl = 1; break;
        }
        int pad = width > sl ? width - sl : 0;
        if (!left) while (pad--) PUT(zero && *fmt != 's' ? '0' : ' ');
        for (int i = 0; i < sl; i++) PUT(s[i]);
        if (left) while (pad--) PUT(' ');
    }
    if (n > 0) out[len < n ? len : n - 1] = 0;
    return len < n ? len : n - 1;
#undef PUT
}

/* kernel printf: writes straight to the UART (handler context) */
void kprintf(const char *fmt, ...)
{
    char buf[160]; va_list ap;
    va_start(ap, fmt); int n = vformat(buf, sizeof buf, fmt, ap); va_end(ap);
    uart_write(buf, (uint32_t)n);
}

/* user printf: formats on the task stack, then one write syscall */
int printf(const char *fmt, ...)
{
    char buf[160]; va_list ap;
    va_start(ap, fmt); int n = vformat(buf, sizeof buf, fmt, ap); va_end(ap);
    return sys_write(buf, (uint32_t)n);
}
