#include "trace.h"

#include "board.h"
#include "stm32mp1.h"

#include <stdarg.h>

/*
 * Lives in its own section so the linker script can place it in MCU SRAM and
 * export its bounds. NOLOAD, so remoteproc does not have to transfer 8 KiB of
 * zeroes on every start.
 *
 * Linux reads this buffer directly, concurrently with us writing it, so the
 * writes are volatile and ordered. It is a debug channel: a torn line at the
 * wrap point is acceptable, a compiler-reordered one is not.
 */
__attribute__((section(".trace_buffer"), used, aligned(8)))
static volatile char trace_buf[BOARD_TRACE_BUFFER_SIZE];

static volatile uint32_t trace_head;

void trace_init(void)
{
    for (uint32_t i = 0; i < BOARD_TRACE_BUFFER_SIZE; i++) {
        trace_buf[i] = '\0';
    }
    trace_head = 0;
    dsb();
}

uint32_t trace_buffer_addr(void)
{
    return (uint32_t)(uintptr_t)trace_buf;
}

uint32_t trace_buffer_size(void)
{
    return BOARD_TRACE_BUFFER_SIZE;
}

static void trace_putc_raw(char c)
{
    uint32_t head = trace_head;

    trace_buf[head] = c;
    head++;

    if (head >= BOARD_TRACE_BUFFER_SIZE) {
        head = 0;
    }

    /* Keep the byte after the cursor NUL so `cat` stops at the newest text. */
    trace_buf[head] = '\0';
    trace_head = head;
}

void trace_write(const char *data, size_t len)
{
    uint32_t primask = irq_save();

    for (size_t i = 0; i < len; i++) {
        trace_putc_raw(data[i]);
    }

    dsb();
    irq_restore(primask);
}

void trace_puts(const char *s)
{
    size_t len = 0;

    while (s[len] != '\0') {
        len++;
    }
    trace_write(s, len);
}

/* ------------------------------------------------------------------------- */

struct trace_sink {
    char buf[256];
    size_t len;
};

static void sink_putc(struct trace_sink *sink, char c)
{
    if (sink->len < sizeof(sink->buf)) {
        sink->buf[sink->len++] = c;
    }
}

static void sink_puts(struct trace_sink *sink, const char *s)
{
    while (*s != '\0') {
        sink_putc(sink, *s++);
    }
}

static void sink_unsigned(struct trace_sink *sink, unsigned long value,
                          unsigned long base, int upper, unsigned int pad,
                          char pad_char)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[11];
    unsigned int n = 0;

    do {
        tmp[n++] = digits[value % base];
        value /= base;
    } while (value != 0 && n < sizeof(tmp));

    while (n < pad && n < sizeof(tmp)) {
        tmp[n++] = pad_char;
    }

    while (n > 0) {
        sink_putc(sink, tmp[--n]);
    }
}

static void sink_signed(struct trace_sink *sink, long value, unsigned int pad,
                        char pad_char)
{
    unsigned long magnitude;

    if (value < 0) {
        sink_putc(sink, '-');
        /* Negate in unsigned space so LONG_MIN does not overflow. */
        magnitude = 0UL - (unsigned long)value;
    } else {
        magnitude = (unsigned long)value;
    }

    sink_unsigned(sink, magnitude, 10, 0, pad, pad_char);
}

void trace_printf(const char *fmt, ...)
{
    struct trace_sink sink;
    va_list args;

    sink.len = 0;
    va_start(args, fmt);

    while (*fmt != '\0') {
        char pad_char;
        unsigned int pad;
        int is_long;

        if (*fmt != '%') {
            sink_putc(&sink, *fmt++);
            continue;
        }

        fmt++;

        pad_char = ' ';
        pad = 0;
        is_long = 0;

        if (*fmt == '0') {
            pad_char = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            pad = pad * 10U + (unsigned int)(*fmt - '0');
            fmt++;
        }

        /* uint32_t is "unsigned long" in this ABI, so %lu / %lx are the
         * natural spellings and must be accepted. */
        while (*fmt == 'l') {
            is_long = 1;
            fmt++;
        }

        switch (*fmt) {
        case 's': {
            const char *s = va_arg(args, const char *);
            sink_puts(&sink, s != NULL ? s : "(null)");
            break;
        }
        case 'c':
            sink_putc(&sink, (char)va_arg(args, int));
            break;
        case 'd':
        case 'i':
            sink_signed(&sink,
                        is_long ? va_arg(args, long) : (long)va_arg(args, int),
                        pad, pad_char);
            break;
        case 'u':
            sink_unsigned(&sink,
                          is_long ? va_arg(args, unsigned long)
                                  : (unsigned long)va_arg(args, unsigned int),
                          10, 0, pad, pad_char);
            break;
        case 'x':
            sink_unsigned(&sink,
                          is_long ? va_arg(args, unsigned long)
                                  : (unsigned long)va_arg(args, unsigned int),
                          16, 0, pad, pad_char);
            break;
        case 'X':
            sink_unsigned(&sink,
                          is_long ? va_arg(args, unsigned long)
                                  : (unsigned long)va_arg(args, unsigned int),
                          16, 1, pad, pad_char);
            break;
        case 'p':
            sink_puts(&sink, "0x");
            sink_unsigned(&sink, (unsigned long)(uintptr_t)va_arg(args, void *),
                          16, 0, 8, '0');
            break;
        case '%':
            sink_putc(&sink, '%');
            break;
        case '\0':
            /* Trailing '%' with nothing after it. */
            continue;
        default:
            sink_putc(&sink, '%');
            sink_putc(&sink, *fmt);
            break;
        }

        fmt++;
    }

    va_end(args);

    trace_write(sink.buf, sink.len);
}
