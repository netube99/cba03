#ifndef CORE_LOG_H
#define CORE_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define LOG_LEVEL_VAL_NONE (-1)
#define LOG_LEVEL_VAL_ERROR 0
#define LOG_LEVEL_VAL_WARN 1
#define LOG_LEVEL_VAL_INFO 2
#define LOG_LEVEL_VAL_DEBUG 3

typedef enum
{
    LOG_LEVEL_NONE = LOG_LEVEL_VAL_NONE,
    LOG_LEVEL_ERROR = LOG_LEVEL_VAL_ERROR,
    LOG_LEVEL_WARN = LOG_LEVEL_VAL_WARN,
    LOG_LEVEL_INFO = LOG_LEVEL_VAL_INFO,
    LOG_LEVEL_DEBUG = LOG_LEVEL_VAL_DEBUG,
} log_level_t;

typedef void (*log_write_fn_t)(const char *data, size_t len, const void *ctx);
typedef uint32_t (*log_tick_fn_t)(void);
typedef bool (*log_lock_fn_t)(void *ctx);
typedef void (*log_unlock_fn_t)(void *ctx);

/**
 * @brief Configure the log output sink and optional monotonic timestamp source.
 * @note  Not thread-safe; call once during Stage 2 initialization.
 */
void log_init(log_write_fn_t write_fn, const void *ctx, log_tick_fn_t tick_fn);

/**
 * @brief Register optional serialization callbacks for multi-task RTOS logging.
 * @note  If @p lock_fn returns false (e.g., mutex timeout), the line is dropped.
 */
void log_set_lock(log_lock_fn_t lock_fn, log_unlock_fn_t unlock_fn, void *ctx);

/**
 * @brief Switch logging into lockless panic mode for fatal/assert paths.
 *
 * Clears any registered lock callbacks to prevent deadlocks inside ISRs or
 * critical sections, optionally replaces the sink with a tick-ISR-free
 * emergency writer (pass NULL to keep current sink), and ensures ERROR logs
 * are not filtered out.
 */
void log_enter_panic_mode(log_write_fn_t emergency_sink, const void *ctx);

void log_set_level(log_level_t level);
log_level_t log_get_level(void);

#ifndef LOG_COMPILE_LEVEL
#define LOG_COMPILE_LEVEL LOG_LEVEL_VAL_DEBUG
#endif

/**
 * @brief Format and emit a log line through the configured sink.
 * @note  Thread-safe when a lock callback is registered via @ref log_set_lock.
 * @note  NOT ISR-safe unless in panic mode with an ISR-safe sink.
 */
void log_printf(log_level_t level, const char *tag, const char *fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;

#if LOG_COMPILE_LEVEL >= LOG_LEVEL_VAL_ERROR
#define LOG_E(tag, ...) log_printf(LOG_LEVEL_ERROR, (tag), __VA_ARGS__)
#else
#define LOG_E(tag, ...) ((void)0)
#endif

#if LOG_COMPILE_LEVEL >= LOG_LEVEL_VAL_WARN
#define LOG_W(tag, ...) log_printf(LOG_LEVEL_WARN, (tag), __VA_ARGS__)
#else
#define LOG_W(tag, ...) ((void)0)
#endif

#if LOG_COMPILE_LEVEL >= LOG_LEVEL_VAL_INFO
#define LOG_I(tag, ...) log_printf(LOG_LEVEL_INFO, (tag), __VA_ARGS__)
#else
#define LOG_I(tag, ...) ((void)0)
#endif

#if LOG_COMPILE_LEVEL >= LOG_LEVEL_VAL_DEBUG
#define LOG_D(tag, ...) log_printf(LOG_LEVEL_DEBUG, (tag), __VA_ARGS__)
#else
#define LOG_D(tag, ...) ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif /* CORE_LOG_H */
