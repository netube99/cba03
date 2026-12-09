#ifndef TESTS_TEST_HARNESS_H
#define TESTS_TEST_HARNESS_H

#include "core/err.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define TEST_ASSERT(cond)                                                                         \
    do                                                                                            \
    {                                                                                             \
        if (!(cond))                                                                              \
        {                                                                                         \
            (void)fprintf(stderr, "TEST_ASSERT failed: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            abort();                                                                              \
        }                                                                                         \
    } while (0)

#define TEST_ASSERT_EQ_U32(actual, expected)                                               \
    do                                                                                     \
    {                                                                                      \
        uint32_t test_act_u32 = (uint32_t)(actual);                                        \
        uint32_t test_exp_u32 = (uint32_t)(expected);                                      \
        if (test_act_u32 != test_exp_u32)                                                  \
        {                                                                                  \
            (void)fprintf(stderr, "TEST_ASSERT_EQ_U32 failed: %s=%lu != %s=%lu (%s:%d)\n", \
                          #actual, (unsigned long)test_act_u32, #expected,                 \
                          (unsigned long)test_exp_u32, __FILE__, __LINE__);                \
            abort();                                                                       \
        }                                                                                  \
    } while (0)

#define TEST_ASSERT_ERR(actual, expected)                                                     \
    do                                                                                        \
    {                                                                                         \
        keel_err_t test_act_err = (actual);                                                   \
        keel_err_t test_exp_err = (expected);                                                 \
        if (test_act_err != test_exp_err)                                                     \
        {                                                                                     \
            (void)fprintf(stderr, "TEST_ASSERT_ERR failed: %s=%s(%d) != %s=%s(%d) (%s:%d)\n", \
                          #actual, keel_err_str(test_act_err), (int)test_act_err, #expected,  \
                          keel_err_str(test_exp_err), (int)test_exp_err, __FILE__, __LINE__); \
            abort();                                                                          \
        }                                                                                     \
    } while (0)

#endif /* TESTS_TEST_HARNESS_H */
