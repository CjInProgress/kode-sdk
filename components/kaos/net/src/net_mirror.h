/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file net_mirror.h
 * @brief The mirror over HTTP's pure decisions: a part's head, when to ask for a frame, why it ended.
 */
#ifndef NET_MIRROR_H_
#define NET_MIRROR_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kaos.h"

#ifdef __cplusplus
extern "C" {
#endif

#define KMIRROR_MS_PER_S      1000U   /**< Milliseconds in a second. */
#define KMIRROR_TENTHS        10U     /**< Tenths in one.            */

/** @brief The boundary between two parts. */
#define KMIRROR_BOUNDARY      "kodeframe"

/** @brief The request's content type. */
#define KMIRROR_CONTENT_TYPE  "multipart/x-mixed-replace; boundary=" KMIRROR_BOUNDARY

/** @brief What closes a part, after the JPEG's bytes. */
#define KMIRROR_PART_TAIL     "\r\n"

/** @brief Bytes that hold any part's head, terminator included. */
#define KMIRROR_PART_HEAD_MAX 80U

/** @brief How long after the open an answer that refuses the stream is a
 *         refusal of the order, in milliseconds. */
#define KMIRROR_REFUSE_MS     3000U

/** @brief How long every frame may be refused before the stream ends, in
 *         milliseconds. */
#define KMIRROR_BLANK_MS      5000U

/** @brief The longest between two refusals that count together, in
 *         milliseconds: past the KMIRROR_HTTP_IDLE_MS between two asks of a
 *         still glass, so refusals answered at once count together. A longer
 *         wait, with no frame asked for or for a late answer, starts the
 *         count again. */
#define KMIRROR_BLANK_GAP_MS  3000U

/** @brief Milliseconds between two frames asked for. */
#define KMIRROR_PACE_MS       (KMIRROR_MS_PER_S / KMIRROR_HTTP_FPS_MAX)

/** @brief What to ask AO_Display for now. */
typedef enum {
    KMIRROR_ASK_NO = 0,    /**< Nothing.                                    */
    KMIRROR_ASK_CHANGED,   /**< A frame, if the glass changed.              */
    KMIRROR_ASK_ALWAYS     /**< A frame, changed or not.                    */
} kmirror_ask_t;

/**
 * @brief Write what goes before a part's JPEG: the boundary and its headers.
 *
 * @param out Receives the head and a terminator; the empty string when it
 *            does not fit.
 * @param cap Bytes @p out holds; KMIRROR_PART_HEAD_MAX fits any part.
 * @param len The JPEG's length.
 * @return The head's length without the terminator; 0 when it does not fit
 *         with it, or @p out is NULL.
 */
size_t kmirror_part_head(char *out, size_t cap, uint32_t len);

/**
 * @brief Whether a frame is asked for now.
 *
 * The first one is asked for at once, changed or not. From then on one every
 * KMIRROR_PACE_MS, changed or not once
 * KMIRROR_HTTP_IDLE_MS have passed with no part sent.
 *
 * @param first         No frame has been asked for yet.
 * @param since_ask_ms  Milliseconds since the last ask.
 * @param since_sent_ms Milliseconds since the last part was sent.
 * @return What to ask for.
 */
kmirror_ask_t kmirror_ask(bool first, uint32_t since_ask_ms, uint32_t since_sent_ms);

/**
 * @brief Why the service's answer ends the stream.
 *
 * @param status        The HTTP status.
 * @param since_open_ms Milliseconds since the stream was opened.
 * @return KMIRROR_W_REFUSED for a 401, 403 or 404 within KMIRROR_REFUSE_MS;
 *         KMIRROR_W_EXPIRED for all else.
 */
kmirror_why_t kmirror_answer_why(uint16_t status, uint32_t since_open_ms);

/**
 * @brief The frames a second, in tenths, rounded to the nearest.
 *
 * @param frames Frames sent.
 * @param ran_ms Milliseconds they took.
 * @return The rate; 0 when @p ran_ms is 0, UINT16_MAX when it is larger.
 */
uint16_t kmirror_fps_x10(uint32_t frames, uint32_t ran_ms);

/**
 * @brief The seconds a stream has left, rounded up.
 *
 * @param secs   Seconds it was ordered for.
 * @param ran_ms Milliseconds it has run.
 * @return The seconds left; 0 once the time is up.
 */
uint32_t kmirror_left_s(uint32_t secs, uint32_t ran_ms);

/**
 * @brief Whether a stream has run the time it was ordered for.
 *
 * @param secs   Seconds it was ordered for.
 * @param ran_ms Milliseconds it has run.
 * @return true once @p secs have passed.
 */
bool kmirror_time_up(uint32_t secs, uint32_t ran_ms);

#ifdef __cplusplus
}
#endif

#endif /* NET_MIRROR_H_ */
