/* kprintf.c - A small printf for the kernel (output goes to COM1) */
#include "kprintf.h"
#include "serial.h"
#include "string.h"
#include "io.h"

/* Print 'str' inside a field of 'width' characters */
static void put_padded(const char* str, int width, bool left, char pad) {
    int len = (int)strlen(str);
    if (!left) {
        while (len < width) { serial_putc(pad); width--; }
    }
    serial_puts(str);
    if (left) {
        while (len < width) { serial_putc(' '); width--; }
    }
}

/* Convert an unsigned number to text in the given base */
static void utoa(uint32_t value, int base, char* out) {
    char tmp[12];
    int i = 0, j = 0;
    const char* digits = "0123456789abcdef";

    do {
        tmp[i++] = digits[value % base];
        value /= base;
    } while (value);

    while (i > 0) {
        out[j++] = tmp[--i];
    }
    out[j] = '\0';
}

void kprintf(const char* fmt, ...) {
    va_list ap;
    char buf[16];

    /* One kprintf call is printed as a whole: other processes
       cannot cut into the middle of the line. */
    uint32_t mask = irq_disable();

    va_start(ap, fmt);
    while (*fmt) {
        if (*fmt != '%') {
            serial_putc(*fmt++);
            continue;
        }
        fmt++;

        /* flags and width */
        bool left = FALSE;
        char pad = ' ';
        int width = 0;
        if (*fmt == '-') { left = TRUE; fmt++; }
        if (*fmt == '0') { pad = '0'; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }

        switch (*fmt) {
        case 'd': {
            int v = va_arg(ap, int);
            if (v < 0) {
                buf[0] = '-';
                utoa(0u - (uint32_t)v, 10, buf + 1);
            } else {
                utoa((uint32_t)v, 10, buf);
            }
            put_padded(buf, width, left, pad);
            break;
        }
        case 'u':
            utoa(va_arg(ap, uint32_t), 10, buf);
            put_padded(buf, width, left, pad);
            break;
        case 'x':
            utoa(va_arg(ap, uint32_t), 16, buf);
            put_padded(buf, width, left, pad);
            break;
        case 'p':
            serial_puts("0x");
            utoa(va_arg(ap, uint32_t), 16, buf);
            put_padded(buf, 8, FALSE, '0');
            break;
        case 's': {
            const char* s = va_arg(ap, const char*);
            put_padded(s ? s : "(null)", width, left, ' ');
            break;
        }
        case 'c':
            serial_putc((char)va_arg(ap, int));
            break;
        case '%':
            serial_putc('%');
            break;
        default:            /* unknown format: print it as it is */
            serial_putc('%');
            serial_putc(*fmt);
            break;
        }
        if (*fmt) fmt++;
    }
    va_end(ap);

    irq_restore(mask);
}
