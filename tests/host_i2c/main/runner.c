/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file runner.c
 * @brief Entry point of the khal_i2c suite.
 */
#include <stdlib.h>

#include "unity.h"

#include "fakes.h"

void setUp(void)
{
    fake_reset();
}

/** @brief After every case: nothing touched the bus without holding it, and nobody kept it. */
void tearDown(void)
{
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, g_viol_lock, "the bus was used by somebody not holding it");
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, g_viol_pending, "a transfer ended with another one's completion");
    TEST_ASSERT_EQUAL_INT32_MESSAGE(0, g_lock_depth, "the bus was not given back");
}

void app_main(void)
{
    UNITY_BEGIN();
    unity_run_all_tests();
    exit(UNITY_END());
}
