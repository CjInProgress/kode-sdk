/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_net_mirror.c
 * @brief The mirror over HTTP's pure decisions: a part's head, when a frame is asked for, why it ended.
 */
#include <stdio.h>
#include <string.h>

#include "unity.h"

#include "kaos.h"
#include "net_mirror.h"

/** @brief The head of a part of 19633 bytes, as the contract writes it. */
static const char HEAD_19633[] =
    "--kodeframe\r\nContent-Type: image/jpeg\r\nContent-Length: 19633\r\n\r\n";

TEST_CASE("a part's head is the contract's, byte for byte", "[net_mirror]")
{
    char         buf[KMIRROR_PART_HEAD_MAX];
    char         big[sizeof(buf)];
    size_t const len = strlen(HEAD_19633);

    TEST_ASSERT_EQUAL_UINT(len, kmirror_part_head(buf, sizeof(buf), 19633U));
    TEST_ASSERT_EQUAL_STRING(HEAD_19633, buf);

    /* The largest frame there is fits the buffer. */
    (void)snprintf(big, sizeof(big), "--kodeframe\r\nContent-Type: image/jpeg\r\n"
                   "Content-Length: %u\r\n\r\n", (unsigned)KSHOT_JPEG_CAP);
    TEST_ASSERT_EQUAL_UINT(strlen(big),
                           kmirror_part_head(buf, sizeof(buf), KSHOT_JPEG_CAP));
    TEST_ASSERT_EQUAL_STRING(big, buf);

    /* Room for the head but not for its terminator. */
    TEST_ASSERT_EQUAL_UINT(0U, kmirror_part_head(buf, len, 19633U));
    TEST_ASSERT_EQUAL_STRING("", buf);
    TEST_ASSERT_EQUAL_UINT(len, kmirror_part_head(buf, len + 1U, 19633U));

    /* No room at all: nothing is written. */
    buf[0] = 'x';
    TEST_ASSERT_EQUAL_UINT(0U, kmirror_part_head(buf, 0U, 19633U));
    TEST_ASSERT_EQUAL_CHAR('x', buf[0]);
    TEST_ASSERT_EQUAL_UINT(0U, kmirror_part_head(NULL, sizeof(buf), 19633U));
}

TEST_CASE("a part's bytes on the wire are the contract's", "[net_mirror]")
{
    static const char TYPE[] = "multipart/x-mixed-replace; boundary=kodeframe";
    static const char PART[] =
        "--kodeframe\r\nContent-Type: image/jpeg\r\nContent-Length: 4\r\n\r\nJPEG\r\n";
    char   wire[KMIRROR_PART_HEAD_MAX + sizeof("JPEG") + sizeof(KMIRROR_PART_TAIL)];
    char   head[KMIRROR_PART_HEAD_MAX];
    size_t n;

    TEST_ASSERT_EQUAL_STRING(TYPE, KMIRROR_CONTENT_TYPE);
    TEST_ASSERT_EQUAL_UINT(2U, sizeof(KMIRROR_PART_TAIL) - 1U);
    n = kmirror_part_head(head, sizeof(head), 4U);
    (void)snprintf(wire, sizeof(wire), "%.*s%s%s", (int)n, head, "JPEG", KMIRROR_PART_TAIL);
    TEST_ASSERT_EQUAL_STRING(PART, wire);
}

TEST_CASE("a frame is asked at the pace, and again after two still seconds",
          "[net_mirror]")
{
    TEST_ASSERT_EQUAL(KMIRROR_ASK_ALWAYS, kmirror_ask(true, 0U, 0U));
    /* 1000 / 15 = 66 ms. */
    TEST_ASSERT_EQUAL(KMIRROR_ASK_NO, kmirror_ask(false, 65U, 65U));
    TEST_ASSERT_EQUAL(KMIRROR_ASK_CHANGED, kmirror_ask(false, 66U, 66U));
    TEST_ASSERT_EQUAL(KMIRROR_ASK_CHANGED, kmirror_ask(false, 66U, 1999U));
    TEST_ASSERT_EQUAL(KMIRROR_ASK_ALWAYS, kmirror_ask(false, 66U, 2000U));
    /* Two still seconds do not outrun the pace. */
    TEST_ASSERT_EQUAL(KMIRROR_ASK_NO, kmirror_ask(false, 65U, 2000U));
}

TEST_CASE("the service's answer is refused only early, and only with a refusal",
          "[net_mirror]")
{
    static const uint16_t refusals[] = { 401U, 403U, 404U };
    static const uint16_t others[]   = { 200U, 204U, 410U, 500U };

    for ( size_t i = 0U; i < (sizeof(refusals) / sizeof(refusals[0])); i++ )
    {
        TEST_ASSERT_EQUAL(KMIRROR_W_REFUSED, kmirror_answer_why(refusals[i], 0U));
        TEST_ASSERT_EQUAL(KMIRROR_W_REFUSED, kmirror_answer_why(refusals[i], 3000U));
        TEST_ASSERT_EQUAL(KMIRROR_W_EXPIRED, kmirror_answer_why(refusals[i], 3001U));
    }
    for ( size_t i = 0U; i < (sizeof(others) / sizeof(others[0])); i++ )
    {
        TEST_ASSERT_EQUAL(KMIRROR_W_EXPIRED, kmirror_answer_why(others[i], 0U));
    }
}

TEST_CASE("the rate and the time left survive the clock's wrap and a zero",
          "[net_mirror]")
{
    /* 845 in 91 s is 9.2857 a second. */
    TEST_ASSERT_EQUAL_UINT16(93U, kmirror_fps_x10(845U, 91000U));
    TEST_ASSERT_EQUAL_UINT16(1U, kmirror_fps_x10(1U, 20000U));
    TEST_ASSERT_EQUAL_UINT16(0U, kmirror_fps_x10(1U, 20001U));
    TEST_ASSERT_EQUAL_UINT16(0U, kmirror_fps_x10(0U, 0U));
    TEST_ASSERT_EQUAL_UINT16(0U, kmirror_fps_x10(845U, 0U));
    TEST_ASSERT_EQUAL_UINT16(UINT16_MAX, kmirror_fps_x10(UINT32_MAX, 1U));

    TEST_ASSERT_EQUAL_UINT32(300U, kmirror_left_s(300U, 0U));
    TEST_ASSERT_EQUAL_UINT32(212U, kmirror_left_s(300U, 88001U));
    TEST_ASSERT_EQUAL_UINT32(212U, kmirror_left_s(300U, 88000U));
    TEST_ASSERT_EQUAL_UINT32(1U, kmirror_left_s(300U, 299999U));
    TEST_ASSERT_EQUAL_UINT32(0U, kmirror_left_s(300U, 300000U));
    TEST_ASSERT_EQUAL_UINT32(0U, kmirror_left_s(300U, UINT32_MAX));

    TEST_ASSERT_FALSE(kmirror_time_up(300U, 299999U));
    TEST_ASSERT_TRUE(kmirror_time_up(300U, 300000U));
    TEST_ASSERT_TRUE(kmirror_time_up(300U, UINT32_MAX));
}

TEST_CASE("every reason has its word", "[net_mirror]")
{
    TEST_ASSERT_EQUAL_STRING("-", kmirror_why_word((uint8_t)KMIRROR_W_NONE));
    TEST_ASSERT_EQUAL_STRING("stopped", kmirror_why_word((uint8_t)KMIRROR_W_STOPPED));
    TEST_ASSERT_EQUAL_STRING("time", kmirror_why_word((uint8_t)KMIRROR_W_TIME));
    TEST_ASSERT_EQUAL_STRING("expired", kmirror_why_word((uint8_t)KMIRROR_W_EXPIRED));
    TEST_ASSERT_EQUAL_STRING("refused", kmirror_why_word((uint8_t)KMIRROR_W_REFUSED));
    TEST_ASSERT_EQUAL_STRING("network", kmirror_why_word((uint8_t)KMIRROR_W_NETWORK));
    TEST_ASSERT_EQUAL_STRING("channel", kmirror_why_word((uint8_t)KMIRROR_W_CHANNEL));
    TEST_ASSERT_EQUAL_STRING("replaced", kmirror_why_word((uint8_t)KMIRROR_W_REPLACED));
    TEST_ASSERT_EQUAL_STRING("display", kmirror_why_word((uint8_t)KMIRROR_W_DISPLAY));
    TEST_ASSERT_EQUAL_STRING("resting", kmirror_why_word((uint8_t)KMIRROR_W_RESTING));
    TEST_ASSERT_EQUAL_STRING("-", kmirror_why_word((uint8_t)KMIRROR_W_RESTING + 1U));
    TEST_ASSERT_EQUAL_STRING("-", kmirror_why_word(99U));
}
