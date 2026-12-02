/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_kdrv_net_sntp.c
 * @brief The time client's start and stop, as esp_netif sees them.
 */
#include "unity.h"

#include "kdrv_net.h"
#include "sntp_stub.h"

/** @brief An answer nobody gives here. */
static void never_synced(uint64_t unix_s)
{
    (void)unix_s;
}

/* `time_auto` off stops the client; on starts it again. A stop with no client
 * is nothing, and a client stopped is one sync_now refuses, as before it was
 * ever started. */
TEST_CASE("the time client stops once, and a start after the stop makes it again",
          "[kdrv_net_sntp]")
{
    sntp_stub_reset();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_sntp_stop());
    TEST_ASSERT_EQUAL_UINT(0U, sntp_stub_deinits());

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_sntp_start(&never_synced));
    TEST_ASSERT_EQUAL_UINT(1U, sntp_stub_inits());

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_sntp_stop());
    TEST_ASSERT_EQUAL_UINT(1U, sntp_stub_deinits());
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_sntp_stop());
    TEST_ASSERT_EQUAL_UINT(1U, sntp_stub_deinits());
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kdrv_net_sntp_sync_now());

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_sntp_start(&never_synced));
    TEST_ASSERT_EQUAL_UINT(2U, sntp_stub_inits());
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_sntp_sync_now());

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_sntp_stop());
}
