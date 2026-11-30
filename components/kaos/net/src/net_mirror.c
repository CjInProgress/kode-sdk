/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file net_mirror.c
 * @brief The mirror over HTTP's pure decisions. The contract is net_mirror.h.
 */
#include "net_mirror.h"

#include <stdio.h>

#define MIRROR_MS_PER_S    1000U   /**< Milliseconds in a second.                */
#define MIRROR_TENTHS      10U     /**< Tenths in one.                           */
#define MIRROR_HTTP_UNAUTH 401U    /**< The status of a bearer not taken.        */
#define MIRROR_HTTP_FORBID 403U    /**< The status of an order not allowed.      */
#define MIRROR_HTTP_NONE   404U    /**< The status of a token nobody waits for.  */

/** @brief Milliseconds between two frames asked for. */
#define MIRROR_PACE_MS     (MIRROR_MS_PER_S / KMIRROR_HTTP_FPS_MAX)

/** @brief How many reasons there are, KMIRROR_W_NONE included. */
#define MIRROR_WHY_COUNT   ((uint32_t)KMIRROR_W_RESTING + 1U)

const char *kmirror_why_word(uint8_t why)
{
    static const char *const words[MIRROR_WHY_COUNT] = {
        [KMIRROR_W_NONE]     = "-",
        [KMIRROR_W_STOPPED]  = "stopped",
        [KMIRROR_W_TIME]     = "time",
        [KMIRROR_W_EXPIRED]  = "expired",
        [KMIRROR_W_REFUSED]  = "refused",
        [KMIRROR_W_NETWORK]  = "network",
        [KMIRROR_W_CHANNEL]  = "channel",
        [KMIRROR_W_REPLACED] = "replaced",
        [KMIRROR_W_DISPLAY]  = "display",
        [KMIRROR_W_RESTING]  = "resting"
    };
    const char *word = words[KMIRROR_W_NONE];

    if ( MIRROR_WHY_COUNT > why )
    {
        word = words[why];
    }
    return word;
}

size_t kmirror_part_head(char *out, size_t cap, uint32_t len)
{
    size_t n = 0U;

    if ( (NULL != out) && (0U < cap) )
    {
        int const w = snprintf(out, cap, "--kodeframe\r\n"
                               "Content-Type: image/jpeg\r\n"
                               "Content-Length: %lu\r\n\r\n", (unsigned long)len);

        if ( (0 < w) && ((size_t)w < cap) )
        {
            n = (size_t)w;
        }
        else
        {
            out[0] = '\0';
        }
    }
    return n;
}

kmirror_ask_t kmirror_ask(bool first, uint32_t since_ask_ms, uint32_t since_sent_ms)
{
    kmirror_ask_t ask = KMIRROR_ASK_NO;

    if ( first )
    {
        ask = KMIRROR_ASK_ALWAYS;
    }
    else if ( MIRROR_PACE_MS > since_ask_ms )
    {
        /* Not before the pace. */
    }
    else if ( KMIRROR_HTTP_IDLE_MS <= since_sent_ms )
    {
        ask = KMIRROR_ASK_ALWAYS;
    }
    else
    {
        ask = KMIRROR_ASK_CHANGED;
    }
    return ask;
}

kmirror_why_t kmirror_answer_why(uint16_t status, uint32_t since_open_ms)
{
    kmirror_why_t why = KMIRROR_W_EXPIRED;

    if ( (KMIRROR_REFUSE_MS >= since_open_ms)
         && ((MIRROR_HTTP_UNAUTH == status) || (MIRROR_HTTP_FORBID == status)
             || (MIRROR_HTTP_NONE == status)) )
    {
        why = KMIRROR_W_REFUSED;
    }
    return why;
}

uint16_t kmirror_fps_x10(uint32_t frames, uint32_t ran_ms)
{
    uint64_t rate = 0U;

    if ( 0U < ran_ms )
    {
        uint64_t const ran = ran_ms;

        rate = (((uint64_t)frames * MIRROR_TENTHS * MIRROR_MS_PER_S) + (ran / 2U)) / ran;
    }
    if ( UINT16_MAX < rate )
    {
        rate = UINT16_MAX;
    }
    return (uint16_t)rate;
}

uint32_t kmirror_left_s(uint32_t secs, uint32_t ran_ms)
{
    uint32_t left = 0U;

    if ( !kmirror_time_up(secs, ran_ms) )
    {
        /* Whole seconds run, rounded down: what is left is rounded up. */
        left = secs - (ran_ms / MIRROR_MS_PER_S);
    }
    return left;
}

bool kmirror_time_up(uint32_t secs, uint32_t ran_ms)
{
    return ((uint64_t)secs * MIRROR_MS_PER_S) <= ran_ms;
}
