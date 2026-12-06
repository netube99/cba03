#include "core/log.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef LOG_LINE_BUF_SIZE
#define LOG_LINE_BUF_SIZE 128u
#endif

#define LOG_FLAG_LEFT 0x01u
#define LOG_FLAG_ZERO 0x02u
#define LOG_FLAG_PREC 0x04u

typedef enum
{
    LOG_LEN_DEFAULT = 0,
    LOG_LEN_HH = 1,
    LOG_LEN_H = 2,
    LOG_LEN_L = 3,
    LOG_LEN_LL = 4,
    LOG_LEN_Z = 5,
    LOG_LEN_T = 6,
    LOG_LEN_J = 7,
} log_len_mod_t;

typedef struct
{
    char *buf;
    size_t cap;
    size_t pos;
    bool truncated;
} log_buf_t;

typedef struct
{
    uint16_t width;
    uint16_t precision;
    uint8_t flags;
} log_fmt_spec_t;

static log_write_fn_t g_write_fn = NULL;
static const void *g_write_ctx = NULL;
static log_tick_fn_t g_tick_fn = NULL;
static log_lock_fn_t g_lock_fn = NULL;
static log_unlock_fn_t g_unlock_fn = NULL;
static void *g_lock_ctx = NULL;
static log_level_t g_log_level = LOG_LEVEL_INFO;

static char level_char(log_level_t level)
{
    switch (level)
    {
    case LOG_LEVEL_ERROR:
        return 'E';
    case LOG_LEVEL_WARN:
        return 'W';
    case LOG_LEVEL_INFO:
        return 'I';
    case LOG_LEVEL_DEBUG:
        return 'D';
    default:
        return '?';
    }
}

static void buf_putc(log_buf_t *out, char ch)
{
    if (out->pos < out->cap)
    {
        out->buf[out->pos] = ch;
        out->pos++;
    }
    else
    {
        out->truncated = true;
    }
}

static void buf_pad(log_buf_t *out, char ch, size_t count)
{
    for (size_t i = 0u; (i < count) && (!out->truncated); i++)
    {
        buf_putc(out, ch);
    }
}

static void buf_puts_spec(log_buf_t *out, const char *str,
                          const log_fmt_spec_t *spec)
{
    const char *p = (str != NULL) ? str : "(null)";
    size_t len = 0u;

    while (p[len] != '\0')
    {
        if ((spec != NULL) && ((spec->flags & LOG_FLAG_PREC) != 0u) &&
            (len >= (size_t)spec->precision))
        {
            break;
        }
        len++;
    }

    if ((spec != NULL) && ((spec->flags & LOG_FLAG_LEFT) == 0u) &&
        ((size_t)spec->width > len))
    {
        buf_pad(out, ' ', (size_t)spec->width - len);
    }
    for (size_t i = 0u; (i < len) && (!out->truncated); i++)
    {
        buf_putc(out, p[i]);
    }
    if ((spec != NULL) && ((spec->flags & LOG_FLAG_LEFT) != 0u) &&
        ((size_t)spec->width > len))
    {
        buf_pad(out, ' ', (size_t)spec->width - len);
    }
}

static void buf_puts(log_buf_t *out, const char *str)
{
    buf_puts_spec(out, str, NULL);
}

static void buf_put_u64(log_buf_t *out, uint64_t val, unsigned int base,
                        bool upper, const log_fmt_spec_t *spec, char sign_ch)
{
    char digits[24];
    size_t len = 0u;
    const char *hex = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    size_t total = 0u;
    size_t pad_len = 0u;
    char pad_char = ' ';

    if (val == 0u)
    {
        digits[len++] = '0';
    }
    else if (base == 16u)
    {
        while ((val > 0u) && (len < sizeof(digits)))
        {
            digits[len++] = hex[val & 0xFu];
            val >>= 4u;
        }
    }
    else
    {
        while ((val > 0u) && (len < sizeof(digits)))
        {
            digits[len++] = hex[val % (uint64_t)base];
            val /= (uint64_t)base;
        }
    }

    total = len + ((sign_ch != '\0') ? 1u : 0u);
    if ((spec != NULL) && ((size_t)spec->width > total))
    {
        pad_len = (size_t)spec->width - total;
    }
    if ((spec != NULL) && ((spec->flags & LOG_FLAG_ZERO) != 0u) &&
        ((spec->flags & LOG_FLAG_LEFT) == 0u))
    {
        pad_char = '0';
    }

    if ((sign_ch != '\0') && (pad_char == '0'))
    {
        buf_putc(out, sign_ch);
    }
    if ((spec == NULL) || ((spec->flags & LOG_FLAG_LEFT) == 0u))
    {
        buf_pad(out, pad_char, pad_len);
    }
    if ((sign_ch != '\0') && (pad_char != '0'))
    {
        buf_putc(out, sign_ch);
    }
    while ((len > 0u) && (!out->truncated))
    {
        len--;
        buf_putc(out, digits[len]);
    }
    if ((spec != NULL) && ((spec->flags & LOG_FLAG_LEFT) != 0u))
    {
        buf_pad(out, ' ', pad_len);
    }
}

static void buf_put_i64(log_buf_t *out, int64_t val, const log_fmt_spec_t *spec)
{
    uint64_t uval = 0u;
    char sign_ch = '\0';

    if (val < 0)
    {
        sign_ch = '-';
        uval = (uint64_t)(-(val + 1)) + 1u;
    }
    else
    {
        uval = (uint64_t)val;
    }
    buf_put_u64(out, uval, 10u, false, spec, sign_ch);
}

/* Reason: 32-bit ILP32 and 64-bit LP64 require distinct va_arg types per modifier */
/* NOLINTBEGIN(bugprone-branch-clone) */
static int64_t pop_signed_arg(va_list *args, log_len_mod_t mod)
{
    switch (mod)
    {
    case LOG_LEN_HH:
        return (int64_t)(signed char)va_arg(*args, int);
    case LOG_LEN_H:
        return (int64_t)(short)va_arg(*args, int);
    case LOG_LEN_L:
        return (int64_t)va_arg(*args, long);
    case LOG_LEN_LL:
        return (int64_t)va_arg(*args, long long);
    case LOG_LEN_Z:
        return (int64_t)(ptrdiff_t)va_arg(*args, size_t);
    case LOG_LEN_T:
        return (int64_t)va_arg(*args, ptrdiff_t);
    case LOG_LEN_J:
        return (int64_t)va_arg(*args, intmax_t);
    case LOG_LEN_DEFAULT:
    default:
        return (int64_t)va_arg(*args, int);
    }
}

static uint64_t pop_unsigned_arg(va_list *args, log_len_mod_t mod)
{
    switch (mod)
    {
    case LOG_LEN_HH:
        return (uint64_t)(unsigned char)va_arg(*args, unsigned int);
    case LOG_LEN_H:
        return (uint64_t)(unsigned short)va_arg(*args, unsigned int);
    case LOG_LEN_L:
        return (uint64_t)va_arg(*args, unsigned long);
    case LOG_LEN_LL:
        return (uint64_t)va_arg(*args, unsigned long long);
    case LOG_LEN_Z:
        return (uint64_t)va_arg(*args, size_t);
    case LOG_LEN_T:
        return (uint64_t)(size_t)va_arg(*args, ptrdiff_t);
    case LOG_LEN_J:
        return (uint64_t)va_arg(*args, uintmax_t);
    case LOG_LEN_DEFAULT:
    default:
        return (uint64_t)va_arg(*args, unsigned int);
    }
}
/* NOLINTEND(bugprone-branch-clone) */

static log_len_mod_t parse_len_mod(const char **pp)
{
    const char *p = *pp;

    if (p[0] == 'l')
    {
        *pp = (p[1] == 'l') ? (p + 2) : (p + 1);
        return (p[1] == 'l') ? LOG_LEN_LL : LOG_LEN_L;
    }
    if (p[0] == 'h')
    {
        *pp = (p[1] == 'h') ? (p + 2) : (p + 1);
        return (p[1] == 'h') ? LOG_LEN_HH : LOG_LEN_H;
    }
    if ((p[0] == 'z') || (p[0] == 't') || (p[0] == 'j'))
    {
        char c = p[0];
        *pp = p + 1;
        return (c == 'z') ? LOG_LEN_Z : ((c == 't') ? LOG_LEN_T : LOG_LEN_J);
    }
    return LOG_LEN_DEFAULT;
}

static void log_vformat(log_buf_t *out, const char *fmt, va_list *args)
{
    const char *p = (fmt != NULL) ? fmt : "";

    while (*p != '\0')
    {
        log_fmt_spec_t spec = {0u, 0u, 0u};
        log_len_mod_t len_mod = LOG_LEN_DEFAULT;

        if (*p != '%')
        {
            buf_putc(out, *p);
            p++;
            continue;
        }
        p++;
        while ((*p == '-') || (*p == '0'))
        {
            spec.flags |= (*p == '-') ? LOG_FLAG_LEFT : LOG_FLAG_ZERO;
            p++;
        }
        while ((*p >= '0') && (*p <= '9'))
        {
            spec.width = (uint16_t)((spec.width * 10u) + (uint16_t)(*p - '0'));
            p++;
        }
        if (*p == '.')
        {
            spec.flags |= LOG_FLAG_PREC;
            p++;
            while ((*p >= '0') && (*p <= '9'))
            {
                spec.precision =
                    (uint16_t)((spec.precision * 10u) + (uint16_t)(*p - '0'));
                p++;
            }
        }
        len_mod = parse_len_mod(&p);

        switch (*p)
        {
        case '\0':
            return;
        case '%':
            buf_putc(out, '%');
            break;
        case 'c':
            buf_putc(out, (char)va_arg(*args, int));
            break;
        case 's':
            buf_puts_spec(out, va_arg(*args, const char *), &spec);
            break;
        case 'd':
        case 'i':
            buf_put_i64(out, pop_signed_arg(args, len_mod), &spec);
            break;
        case 'u':
            buf_put_u64(out, pop_unsigned_arg(args, len_mod), 10u, false, &spec,
                        '\0');
            break;
        case 'x':
        case 'X':
            buf_put_u64(out, pop_unsigned_arg(args, len_mod), 16u, (*p == 'X'),
                        &spec, '\0');
            break;
        case 'p':
        {
            log_fmt_spec_t ptr_spec = {(uint16_t)(sizeof(uintptr_t) * 2u), 0u,
                                       LOG_FLAG_ZERO};
            buf_puts(out, "0x");
            buf_put_u64(out, (uint64_t)(uintptr_t)va_arg(*args, void *), 16u,
                        false, &ptr_spec, '\0');
            break;
        }
        default:
            buf_putc(out, '%');
            buf_putc(out, *p);
            break;
        }
        p++;
    }
}

void log_init(log_write_fn_t write_fn, const void *ctx, log_tick_fn_t tick_fn)
{
    g_write_fn = write_fn;
    g_write_ctx = ctx;
    g_tick_fn = tick_fn;
}

void log_set_lock(log_lock_fn_t lock_fn, log_unlock_fn_t unlock_fn, void *ctx)
{
    g_lock_fn = lock_fn;
    g_unlock_fn = unlock_fn;
    g_lock_ctx = ctx;
}

void log_enter_panic_mode(log_write_fn_t emergency_sink, const void *ctx)
{
    g_lock_fn = NULL;
    g_unlock_fn = NULL;
    g_lock_ctx = NULL;
    if (emergency_sink != NULL)
    {
        g_write_fn = emergency_sink;
        g_write_ctx = ctx;
    }
    if (g_log_level < LOG_LEVEL_ERROR)
    {
        g_log_level = LOG_LEVEL_ERROR;
    }
}

void log_set_level(log_level_t level)
{
    g_log_level = level;
}

log_level_t log_get_level(void)
{
    return g_log_level;
}

void log_printf(log_level_t level, const char *tag, const char *fmt, ...)
{
    char buf[LOG_LINE_BUF_SIZE];
    log_buf_t out = {
        .buf = buf,
        .cap = LOG_LINE_BUF_SIZE - 2u,
        .pos = 0u,
        .truncated = false,
    };
    log_fmt_spec_t tick_spec = {6u, 0u, 0u};
    uint32_t tick = 0u;
    va_list args;
    log_write_fn_t write_fn = g_write_fn;
    const void *write_ctx = g_write_ctx;
    log_lock_fn_t lock_fn = g_lock_fn;
    log_unlock_fn_t unlock_fn = g_unlock_fn;
    void *lock_ctx = g_lock_ctx;

    if ((write_fn == NULL) || (level > g_log_level))
    {
        return;
    }

    if (g_tick_fn != NULL)
    {
        tick = g_tick_fn();
    }

    buf_putc(&out, '[');
    buf_put_u64(&out, (uint64_t)tick, 10u, false, &tick_spec, '\0');
    buf_puts(&out, "][");
    buf_putc(&out, level_char(level));
    buf_puts(&out, "][");
    buf_puts(&out, (tag != NULL) ? tag : "-");
    buf_puts(&out, "] ");

    va_start(args, fmt);
    log_vformat(&out, fmt, &args);
    va_end(args);

    if (out.truncated && (out.cap > 0u))
    {
        out.buf[out.cap - 1u] = '~';
    }

    buf[out.pos++] = '\r';
    buf[out.pos++] = '\n';

    if (lock_fn != NULL)
    {
        if (!lock_fn(lock_ctx))
        {
            return;
        }
        write_fn(buf, out.pos, write_ctx);
        if (unlock_fn != NULL)
        {
            unlock_fn(lock_ctx);
        }
    }
    else
    {
        write_fn(buf, out.pos, write_ctx);
    }
}
