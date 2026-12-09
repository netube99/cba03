#include "core/err.h"

const char *keel_err_str(keel_err_t err)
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
