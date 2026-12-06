#ifndef CORE_ERR_H
#define CORE_ERR_H

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief Unified global error code type.
 *
 * All core, OSAL, driver, middleware, BSP, and application APIs return
 * @ref keel_err_t. `KEEL_OK` (0) indicates success; negative values are errors.
 */
typedef enum
{
    KEEL_OK = 0,
    KEEL_ERR_FAIL = -1,
    KEEL_ERR_INVALID_ARG = -2,
    KEEL_ERR_TIMEOUT = -3,
    KEEL_ERR_BUSY = -4,
    KEEL_ERR_NOT_SUPPORTED = -5,
    KEEL_ERR_NOT_INIT = -6,
    KEEL_ERR_NO_MEM = -7,
    KEEL_ERR_NOT_FOUND = -8,
    KEEL_ERR_EMPTY = -9,
    KEEL_ERR_BUFFER_TOO_SMALL = -10,
    KEEL_ERR_IO = -11,
    KEEL_ERR_CRC = -12,
    KEEL_ERR_STATE = -13,
    KEEL_ERR_ALREADY_EXISTS = -14,
} keel_err_t;

/**
 * @brief Convert an @ref keel_err_t value to a human-readable static string.
 */
static inline const char *keel_err_str(keel_err_t err)
{
    switch (err)
    {
    case KEEL_OK:
        return "OK";
    case KEEL_ERR_FAIL:
        return "FAIL";
    case KEEL_ERR_INVALID_ARG:
        return "INVALID_ARG";
    case KEEL_ERR_TIMEOUT:
        return "TIMEOUT";
    case KEEL_ERR_BUSY:
        return "BUSY";
    case KEEL_ERR_NOT_SUPPORTED:
        return "NOT_SUPPORTED";
    case KEEL_ERR_NOT_INIT:
        return "NOT_INIT";
    case KEEL_ERR_NO_MEM:
        return "NO_MEM";
    case KEEL_ERR_NOT_FOUND:
        return "NOT_FOUND";
    case KEEL_ERR_EMPTY:
        return "EMPTY";
    case KEEL_ERR_BUFFER_TOO_SMALL:
        return "BUFFER_TOO_SMALL";
    case KEEL_ERR_IO:
        return "IO";
    case KEEL_ERR_CRC:
        return "CRC";
    case KEEL_ERR_STATE:
        return "STATE";
    case KEEL_ERR_ALREADY_EXISTS:
        return "ALREADY_EXISTS";
    default:
        return "UNKNOWN";
    }
}

#ifdef __cplusplus
}
#endif

#endif /* CORE_ERR_H */
