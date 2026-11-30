/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_kdrv_feed_memory.c
 * @brief The feed with no PSRAM to give.
 *
 * kdrv_net takes its two blocks once and keeps them, so these cases come before
 * any other of the binary: the files are linked, and so run, in their names'
 * order.
 */
#include <string.h>

#include "unity.h"

#include "kdrv_net.h"
#include "host_spies.h"

#define URL     "https://mirror.example.invalid/x"   /**< A feed's URL.    */
#define TYPE    "multipart/x-mixed-replace"          /**< Its type.        */
#define BEARER  "jwt"                                /**< Its bearer.      */

static kode_status_t run(kdrv_net_job_t type)
{
    kdrv_net_req_t req;

    (void)memset(&req, 0, sizeof(req));
    req.type = type;
    return kdrv_net_run(&req);
}

TEST_CASE("a feed and a part with no PSRAM are refused, and nothing is kept",
          "[kdrv_net][feed]")
{
    static const uint8_t body[] = { 1U };

    TEST_ASSERT_NULL_MESSAGE(psram_stub_block(1U, NULL), "a case took PSRAM before this one");
    psram_stub_refuse(true);

    kode_status_t const feed  = kdrv_net_feed_prepare(URL, TYPE, BEARER);
    kode_status_t const part  = kdrv_net_feed_part("h", 1U, body, 1U, "t", 1U);
    kode_status_t const ended = run(KDRV_NET_JOB_FEED_CLOSE);

    psram_stub_refuse(false);
    TEST_ASSERT_EQUAL_INT(KODE_NO_RESOURCES, feed);
    TEST_ASSERT_EQUAL_INT(KODE_NO_RESOURCES, part);
    TEST_ASSERT_EQUAL_INT(KODE_OK, ended);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_NULL(psram_stub_block(1U, NULL));
}

TEST_CASE("a part with no result table says so, and is wiped", "[kdrv_net][feed]")
{
    static const uint8_t body[] = "a part that nobody can report on";
    kdrv_net_http_result_t r;
    size_t                 size = 0U;

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_feed_part("", 0U, body, sizeof(body), "", 0U));

    const unsigned char *const blk = psram_stub_block(sizeof(body), &size);

    TEST_ASSERT_NOT_NULL(blk);
    TEST_ASSERT_TRUE_MESSAGE(memchr(blk, (int)body[0], size) != NULL, "the part is not there");
    psram_stub_refuse(true);

    kode_status_t const rc = run(KDRV_NET_JOB_FEED_PART);

    psram_stub_refuse(false);
    TEST_ASSERT_EQUAL_INT(KODE_NO_RESOURCES, rc);
    TEST_ASSERT_NULL(memchr(blk, (int)body[0], size));
    kdrv_net_http_result(&r);
    TEST_ASSERT_EQUAL_UINT16(0U, r.status);
}
