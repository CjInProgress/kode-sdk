/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_kode_audio.c
 * @brief The waiting audio calls, and the memory each of them lends.
 */
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "unity.h"

#include "qpc.h"
#include "Mockkdrv_es8311.h"

#include "fakes.h"
#include "kaos.h"
#include "kes_fields.h"
#include "khal_sync.h"
#include "kode_sys.h"
#include "kode_sys_internal.h"
#include "kqp.h"
#include "qf_support.h"

/**
 * @brief What a stand-in running inside a wait could not do, if anything.
 *
 * Set instead of asserted, and read back by the case afterwards: a Unity
 * assertion longjmps to the end of the case, and one firing inside a hook -
 * which runs inside the facade call - would skip the claim's release and fail
 * every later audio case with KODE_DENIED. test_kode_ir.c's rule.
 */
static const char *s_hook_fault;

/** @brief What the stand-in reports as the codec's state. */
static const kdrv_es8311_info_t ON_BOARD = {
    .rate    = 48000U,
    .present = true,
    .open    = false,
    .busy    = false,
    .bits    = 16U,
    .volume  = 73U,
    .mic_db  = 18U,
    .mute    = true,
};

/** @brief Fail the case if a hook saw something wrong. */
static void hook_verdict(void)
{
    if ( NULL != s_hook_fault )
    {
        TEST_FAIL_MESSAGE(s_hook_fault);
    }
}

/**
 * @brief Take the one request the call posted, or note that it did not.
 *
 * @param sig The signal it should carry.
 * @return The event, still owned by the queue's reference, or NULL.
 */
static const QEvt *take(enum_t sig)
{
    const QEvt *e = NULL;

    if ( xQueueReceive(AO_Audio->eQueue, &e, 0U) != pdTRUE )
    {
        s_hook_fault = "the call posted nothing to AO_Audio";
        return NULL;
    }
    if ( e->sig != sig )
    {
        s_hook_fault = "the call posted the wrong request to AO_Audio";
        QF_gc(e);
        return NULL;
    }
    return e;
}

/** @brief AO_Audio's info_answer(), by hand. */
static void answer_info(void)
{
    const QEvt * const e = take(AUDIO_INFO_REQ_SIG);

    if ( NULL != e )
    {
        AudioInfoReqEvt const * const q = (AudioInfoReqEvt const *)e;
        if ( NULL == q->out )
        {
            s_hook_fault = "AO_Audio was lent nowhere to answer into";
        }
        else
        {
            *(kdrv_es8311_info_t *)q->out = ON_BOARD;
        }
        if ( NULL != q->ack )
        {
            *q->ack = q->gen;
        }
        khal_sem_signal(q->done);
        QF_gc(e);
    }
}

/** @brief Drop whatever sits, undispatched, in AO_Audio's queue. */
static void drain(void)
{
    const QEvt *e;

    while ( xQueueReceive(AO_Audio->eQueue, &e, 0U) == pdTRUE )
    {
        QF_gc(e);
    }
}

/**
 * @brief A clean facade, AO_Audio's mailbox empty, and a proof of both.
 *
 * The proof is one ordinary info call with the stand-in answering it. A leaked
 * claim is the one failure that spreads, and naming it at the top of the first
 * case after the damage is worth more than the refusals it would cascade into.
 */
static void audio_fresh(void)
{
    kdrv_es8311_info_t probe;

    Mockkdrv_es8311_Init();
    qf_support_init();
    Audio_ctor();
    qf_support_give_queue(AO_Audio);
    drain();
    fake_sem_reset();
    fake_time_reset();
    fake_klog_reset();
    s_hook_fault = NULL;

    fake_sem_wait_hook(&answer_info);
    TEST_ASSERT_NOT_EQUAL_INT_MESSAGE(
        KODE_DENIED, kode_block_audio_info(&probe),
        "the audio facade was still dirty when this case began: an earlier "
        "case left a waiting audio call without releasing its claim");

    drain();
    fake_sem_reset();
    fake_time_reset();
    s_hook_fault = NULL;
}

TEST_CASE("kode_block_audio_info fills the caller's struct once the answer arrives",
          "[kode_audio]")
{
    kdrv_es8311_info_t got;

    audio_fresh();
    (void)memset(&got, 0, sizeof(got));

    fake_sem_wait_hook(&answer_info);
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_block_audio_info(&got));
    hook_verdict();
    TEST_ASSERT_TRUE(got.present);
    TEST_ASSERT_EQUAL_UINT32(48000U, got.rate);
    TEST_ASSERT_EQUAL_UINT8(73U, got.volume);
    TEST_ASSERT_EQUAL_UINT8(18U, got.mic_db);
    TEST_ASSERT_TRUE_MESSAGE(got.mute, "the info lost the mute");
}

TEST_CASE("kode_block_audio_info refuses a NULL struct and posts nothing",
          "[kode_audio]")
{
    audio_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_info(NULL));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue));
}

/* The case M5 of the release audit is about. The wait runs out, the claim is
 * given back, and the request is still in AO_Audio's queue owed an answer.
 * When AO_Audio gets to it, it must write into memory the facade owns: the
 * caller's struct is, on the board, a stack frame that has returned. */
TEST_CASE("a late info answer lands in the facade's own storage, never in the caller's",
          "[kode_audio]")
{
    kdrv_es8311_info_t got;
    kdrv_es8311_info_t sentinel;

    audio_fresh();

    /* A sentinel in every byte, so a write of any width through a stale
     * pointer shows up rather than happening to match. */
    (void)memset(&got, 0x5A, sizeof(got));
    (void)memset(&sentinel, 0x5A, sizeof(sentinel));

    fake_sem_wait_hook(NULL);
    TEST_ASSERT_EQUAL_INT(KODE_TIMEOUT, kode_block_audio_info(&got));
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(&sentinel, &got, sizeof(got),
                                     "a timeout writes nothing at all");
    TEST_ASSERT_EQUAL_UINT_MESSAGE(
        1U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue),
        "there was no abandoned request to be late with");

    answer_info();   /* AO_Audio, late */
    hook_verdict();
    TEST_ASSERT_EQUAL_MEMORY_MESSAGE(
        &sentinel, &got, sizeof(got),
        "AO_Audio answered an abandoned request into the caller's struct: on "
        "the board that address is a stack frame that has returned");

    /* And the late answer is not handed to whoever comes next - its
     * generation is not theirs, and theirs arrives on its own. */
    fake_sem_wait_hook(&answer_info);
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_block_audio_info(&got));
    hook_verdict();
    TEST_ASSERT_EQUAL_UINT8(73U, got.volume);
}

/* The stream speaks the board's one rate and one or two channels, and says no
 * to anything else before a single request is posted - a rate refused here is
 * the whole of the 48 kHz rule, and nothing downstream has to repeat it. */
TEST_CASE("kode_audio_stream refuses another rate, a channel count, or no stream",
          "[kode_audio]")
{
    static const int16_t frames[4] = { 0 };
    size_t               taken     = 99U;

    audio_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_stream_open(44100U, 1U));
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_stream_open(16000U, 2U));
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_stream_open(48000U, 0U));
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_stream_open(48000U, 3U));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue));

    TEST_ASSERT_EQUAL_INT(KODE_DENIED,
                          kode_block_audio_stream_write(frames, 4U, 0U, &taken));
    TEST_ASSERT_EQUAL_size_t_MESSAGE(0U, taken,
                                     "a refused write says nothing went in");
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_stream_close());
}

/* ---- A stream AO_Audio closed for silence ---------------------------------
 *
 * AO_Audio closes a stream nobody writes to (KODE_SYS_AUDIO_STREAM_IDLE_MS),
 * and it cannot reach in here to say so. The facade's claim on the audio path
 * is still the stream's then, so the next call that wants the path asks the
 * driver whether the stream takes writes, and takes over a claim whose stream
 * is shut.
 */

/** @brief What the stream stand-in answers. */
static kode_status_t s_stream_rc;

/** @brief The driver's number of the stream it has open; 0 for none. */
static uint32_t s_stream_now;

/** @brief The number the driver gave the stream it opened last. */
static uint32_t s_stream_serial;

/** @brief The driver saying which stream takes writes. */
static uint32_t say_stream_id(int ncalls)
{
    (void)ncalls;
    return s_stream_now;
}

/** @brief What a call made from inside the close's wait answered. */
static kode_status_t s_nested_rc;

/** @brief AO_Audio answering a stream's open or close with s_stream_rc, by hand. */
static void answer_stream(void)
{
    const QEvt *e = NULL;

    if ( xQueueReceive(AO_Audio->eQueue, &e, 0U) != pdTRUE )
    {
        s_hook_fault = "the call posted nothing to AO_Audio";
    }
    else if ( ((QSignal)AUDIO_STREAM_OPEN_REQ_SIG != e->sig)
              && ((QSignal)AUDIO_STREAM_CLOSE_REQ_SIG != e->sig) )
    {
        s_hook_fault = "the call posted something that is not the stream's";
        QF_gc(e);
    }
    else
    {
        AudioBufEvt const * const q = (AudioBufEvt const *)e;

        /* The driver, as AO_Audio drives it: a stream opened has a new
         * number, and a close leaves none. */
        if ( ((QSignal)AUDIO_STREAM_OPEN_REQ_SIG == e->sig) && (KODE_OK == s_stream_rc) )
        {
            s_stream_serial += 1U;
            s_stream_now     = s_stream_serial;
        }
        if ( (QSignal)AUDIO_STREAM_CLOSE_REQ_SIG == e->sig )
        {
            s_stream_now = 0U;
        }
        if ( NULL != q->rc )
        {
            *q->rc = (uint32_t)s_stream_rc;
        }
        if ( NULL != q->ack )
        {
            *q->ack = q->gen;
        }
        khal_sem_signal(q->done);
        QF_gc(e);
    }
}

/** @brief A stream opened through the facade, with AO_Audio saying yes. */
static void stream_opened(void)
{
    kdrv_es8311_stream_id_StubWithCallback(&say_stream_id);
    s_stream_rc = KODE_OK;
    fake_sem_wait_hook(&answer_stream);
    TEST_ASSERT_EQUAL_INT(KODE_OK,
        kode_block_audio_stream_open(KODE_SYS_AUDIO_RATE_HZ, KODE_SYS_AUDIO_CHANNELS_MONO));
    hook_verdict();
}

/** @brief Close it, with AO_Audio answering @p rc. */
static kode_status_t stream_closed(kode_status_t rc)
{
    s_stream_rc = rc;
    fake_sem_wait_hook(&answer_stream);
    return kode_block_audio_stream_close();
}

TEST_CASE("the facade says its stream is open only while it is the driver's open one",
          "[kode_audio]")
{
    audio_fresh();
    TEST_ASSERT_FALSE_MESSAGE(kode_block_audio_stream_is_open(), "before any open");

    stream_opened();
    TEST_ASSERT_TRUE(kode_block_audio_stream_is_open());
    s_stream_now = 0U;
    TEST_ASSERT_FALSE_MESSAGE(kode_block_audio_stream_is_open(),
                              "AO_Audio shut it for silence");
    s_stream_serial += 1U;
    s_stream_now     = s_stream_serial;
    TEST_ASSERT_FALSE_MESSAGE(kode_block_audio_stream_is_open(),
                              "and the stream an Active Object opened next is not it");

    s_stream_now = 0U;
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, stream_closed(KODE_DENIED));
    hook_verdict();
    TEST_ASSERT_FALSE_MESSAGE(kode_block_audio_stream_is_open(), "after its close");
}

TEST_CASE("an open stream keeps the audio path, and one closed for silence gives it up",
          "[kode_audio]")
{
    audio_fresh();
    stream_opened();

    /* The stream is alive: its claim stands and nothing is posted. */
    TEST_ASSERT_EQUAL_INT(KODE_DENIED,
        kode_block_audio_stream_open(KODE_SYS_AUDIO_RATE_HZ, KODE_SYS_AUDIO_CHANNELS_MONO));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue));

    /* AO_Audio closed it and its writer never came back: the next call has
     * the path. */
    s_stream_now = 0U;
    stream_opened();

    TEST_ASSERT_EQUAL_INT(KODE_OK, stream_closed(KODE_OK));
    hook_verdict();
}

/* The writer that left its stream comes back after an Active Object has opened
 * one of its own: what it writes must not land in that stream. */
TEST_CASE("a write into a stream closed for silence is refused, whoever has the speaker now",
          "[kode_audio]")
{
    static const int16_t frames[4] = { 0 };
    size_t               taken     = 99U;

    audio_fresh();
    stream_opened();

    s_stream_now = 0U;
    TEST_ASSERT_EQUAL_INT(KODE_DENIED,
                          kode_block_audio_stream_write(frames, 4U, 0U, &taken));
    TEST_ASSERT_EQUAL_size_t(0U, taken);
    s_stream_serial += 1U;
    s_stream_now     = s_stream_serial;
    TEST_ASSERT_EQUAL_INT_MESSAGE(KODE_DENIED,
        kode_block_audio_stream_write(frames, 4U, 0U, &taken),
        "another stream is open, and it is not this writer's");

    /* AO_Audio has no stream of this caller's to close; the claim is given
     * back all the same. */
    s_stream_now = 0U;
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, stream_closed(KODE_DENIED));
    hook_verdict();
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_stream_close());

    stream_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, stream_closed(KODE_OK));
    hook_verdict();
}

/** @brief Inside the close's wait: another task asks for the path, then AO_Audio answers the close. */
static void close_raced(void)
{
    s_nested_rc = kode_block_audio_stream_open(KODE_SYS_AUDIO_RATE_HZ,
                                               KODE_SYS_AUDIO_CHANNELS_MONO);
    answer_stream();
}

/* A close shuts the ring first and answers when it has drained. In between
 * the driver takes no writes, and that must not read as a stream AO_Audio
 * closed for silence: the claim is the closing call's until it returns. */
TEST_CASE("a close that is draining still holds the audio path", "[kode_audio]")
{
    audio_fresh();
    stream_opened();

    s_stream_now = 0U;   /* the ring is shut while it drains */
    s_stream_rc  = KODE_OK;
    s_nested_rc  = KODE_OK;
    fake_sem_wait_hook(&close_raced);
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_block_audio_stream_close());
    hook_verdict();
    TEST_ASSERT_EQUAL_INT_MESSAGE(KODE_DENIED, s_nested_rc,
        "a call made while the close drains is refused");
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue),
        "and it posted nothing");
}

/* ---- The microphone's reader -----------------------------------------------
 *
 * Its recording has a number, which AO_Audio answers the open with, and every
 * call after it names that number. The claim is the reader's while its
 * recording runs; one that ended keeps what the ring holds and gives the claim
 * to whoever asks for it.
 */

/** @brief What the reader's stand-in answers. */
static kode_status_t s_mic_rc;

/** @brief The number of the recording the driver runs; 0 for none. */
static uint32_t s_mic_now;

/** @brief The number the driver gave the recording it opened last. */
static uint32_t s_mic_serial;

/** @brief The driver saying whether a recording runs. */
static bool say_mic_on(uint32_t id, int ncalls)
{
    (void)ncalls;
    return (0U != id) && (s_mic_now == id);
}

/** @brief AO_Audio answering the reader's open or close with s_mic_rc, by hand. */
static void answer_mic(void)
{
    const QEvt *e = NULL;

    if ( xQueueReceive(AO_Audio->eQueue, &e, 0U) != pdTRUE )
    {
        s_hook_fault = "the call posted nothing to AO_Audio";
    }
    else if ( ((QSignal)AUDIO_MIC_OPEN_REQ_SIG != e->sig)
              && ((QSignal)AUDIO_MIC_CLOSE_REQ_SIG != e->sig) )
    {
        s_hook_fault = "the call posted something that is not the reader's";
        QF_gc(e);
    }
    else
    {
        AudioBufEvt const * const q = (AudioBufEvt const *)e;

        if ( (QSignal)AUDIO_MIC_CLOSE_REQ_SIG == e->sig )
        {
            s_mic_now = 0U;
        }
        else if ( KODE_OK == s_mic_rc )
        {
            s_mic_serial += 1U;
            s_mic_now     = s_mic_serial;
            if ( NULL != q->got )
            {
                *q->got = s_mic_serial;
            }
        }
        else
        {
            /* Refused: no recording has a number. */
        }
        if ( NULL != q->rc )
        {
            *q->rc = (uint32_t)s_mic_rc;
        }
        if ( NULL != q->ack )
        {
            *q->ack = q->gen;
        }
        khal_sem_signal(q->done);
        QF_gc(e);
    }
}

/** @brief A reader opened through the facade, with AO_Audio saying yes. @return Its number. */
static uint32_t mic_opened(void)
{
    uint32_t id = 0U;

    kdrv_es8311_mic_on_StubWithCallback(&say_mic_on);
    s_mic_rc = KODE_OK;
    fake_sem_wait_hook(&answer_mic);
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_block_audio_mic_open(&id));
    hook_verdict();
    TEST_ASSERT_EQUAL_UINT32(s_mic_serial, id);
    return id;
}

/** @brief Close it, with AO_Audio answering @p rc. */
static kode_status_t mic_closed(uint32_t id, kode_status_t rc)
{
    s_mic_rc = rc;
    fake_sem_wait_hook(&answer_mic);
    return kode_block_audio_mic_close(id);
}

TEST_CASE("the reader's open answers with its recording's number, and holds the audio path",
          "[kode_audio]")
{
    uint32_t id;
    uint32_t second = 99U;

    audio_fresh();
    id = mic_opened();
    TEST_ASSERT_TRUE(kode_block_audio_mic_is_open(id));

    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_mic_open(&second));
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0U, second, "a refused open has no number");
    TEST_ASSERT_EQUAL_INT(KODE_DENIED,
        kode_block_audio_stream_open(KODE_SYS_AUDIO_RATE_HZ, KODE_SYS_AUDIO_CHANNELS_MONO));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue));

    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(id, KODE_OK));
    hook_verdict();
    TEST_ASSERT_FALSE(kode_block_audio_mic_is_open(id));
}

TEST_CASE("a refused reader gives the audio path back", "[kode_audio]")
{
    uint32_t id = 99U;

    audio_fresh();
    s_mic_rc = KODE_NO_RESOURCES;
    fake_sem_wait_hook(&answer_mic);
    TEST_ASSERT_EQUAL_INT(KODE_NO_RESOURCES, kode_block_audio_mic_open(&id));
    hook_verdict();
    TEST_ASSERT_EQUAL_UINT32(0U, id);

    id = mic_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(id, KODE_OK));
    hook_verdict();
}

TEST_CASE("a reader opened for nobody is refused and posts nothing", "[kode_audio]")
{
    audio_fresh();
    kdrv_es8311_mic_on_StubWithCallback(&say_mic_on);
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_mic_open(NULL));
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_mic_close(0U));
    TEST_ASSERT_FALSE(kode_block_audio_mic_is_open(0U));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue));
}

/* The open's wait can end before the codec has opened: the recording that
 * starts afterwards has nobody to read it, so a close is queued behind it. */
TEST_CASE("an open that gives up leaves a close behind it", "[kode_audio]")
{
    uint32_t    id = 99U;
    const QEvt *e;

    audio_fresh();
    fake_sem_wait_hook(NULL);
    TEST_ASSERT_EQUAL_INT(KODE_TIMEOUT, kode_block_audio_mic_open(&id));
    TEST_ASSERT_EQUAL_UINT32(0U, id);

    e = take(AUDIO_MIC_OPEN_REQ_SIG);
    hook_verdict();
    QF_gc(e);
    e = take(AUDIO_MIC_CLOSE_REQ_SIG);
    hook_verdict();
    TEST_ASSERT_NULL(((AudioBufEvt const *)e)->done);
    QF_gc(e);

    id = mic_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(id, KODE_OK));
    hook_verdict();
}

/** @brief The frames the reader's calls below ask for. */
#define MIC_ASKED 480U

/** @brief How long they wait, ms. */
#define MIC_WAIT_MS 250U

TEST_CASE("a read names its recording and hands back what the driver said", "[kode_audio]")
{
    static int16_t frames[MIC_ASKED];
    size_t         got  = 0U;
    size_t         some = 300U;
    uint32_t       id;

    audio_fresh();
    id = mic_opened();

    kdrv_es8311_mic_read_ExpectAndReturn(id, frames, MIC_ASKED, MIC_WAIT_MS, &got, KODE_TIMEOUT);
    kdrv_es8311_mic_read_ReturnThruPtr_got(&some);
    TEST_ASSERT_EQUAL_INT(KODE_TIMEOUT,
        kode_block_audio_mic_read(id, frames, MIC_ASKED, MIC_WAIT_MS, &got));
    TEST_ASSERT_EQUAL_size_t(300U, got);

    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(id, KODE_OK));
    hook_verdict();
}

TEST_CASE("a recording that ended gives up the audio path and keeps its frames", "[kode_audio]")
{
    static int16_t frames[MIC_ASKED];
    size_t         got = 0U;
    uint32_t       id;

    audio_fresh();
    id = mic_opened();

    s_mic_now = 0U;   /* its ring ran full */
    TEST_ASSERT_FALSE(kode_block_audio_mic_is_open(id));
    stream_opened();   /* and another call has the path */

    kdrv_es8311_mic_read_ExpectAndReturn(id, frames, MIC_ASKED, 0U, &got, KODE_OK);
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_block_audio_mic_read(id, frames, MIC_ASKED, 0U, &got));

    /* Its close has nothing to end, and takes nothing from the stream. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_block_audio_mic_close(id));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue));
    TEST_ASSERT_TRUE(kode_block_audio_stream_is_open());
    TEST_ASSERT_EQUAL_INT(KODE_OK, stream_closed(KODE_OK));
    hook_verdict();
}

TEST_CASE("the close of a reader whose recording has ended is no failure", "[kode_audio]")
{
    uint32_t id;

    audio_fresh();
    id        = mic_opened();
    s_mic_now = 0U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(id, KODE_DENIED));
    hook_verdict();

    id = mic_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(id, KODE_OK));
    hook_verdict();
}

/** @brief Inside the reader's close: another task asks for the path, then AO_Audio answers the close. */
static void mic_close_raced(void)
{
    uint32_t id = 0U;

    s_mic_now   = 0U;   /* ended at the close's word, before the answer */
    s_nested_rc = kode_block_audio_mic_open(&id);
    answer_mic();
}

TEST_CASE("a reader's close holds the audio path until it is answered", "[kode_audio]")
{
    uint32_t id;

    audio_fresh();
    id          = mic_opened();
    s_mic_rc    = KODE_OK;
    s_nested_rc = KODE_OK;
    fake_sem_wait_hook(&mic_close_raced);
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_block_audio_mic_close(id));
    hook_verdict();
    TEST_ASSERT_EQUAL_INT_MESSAGE(KODE_DENIED, s_nested_rc,
        "a call made while the close waits is refused");
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue),
        "and it posted nothing");
}

TEST_CASE("a reader's close that could not be asked for leaves it the audio path, to be closed again", "[kode_audio]")
{
    uint32_t id;
    uint32_t second = 0U;

    audio_fresh();
    id = mic_opened();
    TEST_ASSERT_EQUAL_INT(KODE_NO_RESOURCES, mic_closed(id, KODE_NO_RESOURCES));
    hook_verdict();
    s_mic_now = id;   /* nothing ended it */
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kode_block_audio_mic_open(&second));

    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(id, KODE_OK));
    hook_verdict();
    id = mic_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(id, KODE_OK));
    hook_verdict();
}

TEST_CASE("a close AO_Audio never answers gives the audio path back", "[kode_audio]")
{
    uint32_t id;

    audio_fresh();
    id = mic_opened();
    fake_sem_wait_hook(NULL);
    TEST_ASSERT_EQUAL_INT(KODE_TIMEOUT, kode_block_audio_mic_close(id));
    drain();
    TEST_ASSERT_EQUAL_UINT32(id, s_mic_now);   /* nothing ended it */

    id = mic_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(id, KODE_OK));
    hook_verdict();
}

/* One reader's number closes nothing of another's. */
TEST_CASE("a reader closed late leaves the one that came after it alone", "[kode_audio]")
{
    uint32_t first;
    uint32_t second;

    audio_fresh();
    first     = mic_opened();
    s_mic_now = 0U;
    second    = mic_opened();
    TEST_ASSERT_NOT_EQUAL_UINT32(first, second);

    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_block_audio_mic_close(first));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)uxQueueMessagesWaiting(AO_Audio->eQueue));
    TEST_ASSERT_TRUE(kode_block_audio_mic_is_open(second));
    TEST_ASSERT_EQUAL_INT(KODE_OK, mic_closed(second, KODE_OK));
    hook_verdict();
}

/** @brief How many stops a caller looping on the door makes. */
#define STOP_LOOP 64U

TEST_CASE("kode_sys_audio_record_stop posts one static event however often it is called",
          "[kode_audio]")
{
    const QEvt *first;

    audio_fresh();

    for ( uint32_t i = 0U; STOP_LOOP > i; i++ )
    {
        kode_sys_audio_record_stop();
    }
    TEST_ASSERT_EQUAL_UINT32(1U, (uint32_t)uxQueueMessagesWaiting(AO_Audio->eQueue));
    first = take(AUDIO_REC_STOP_REQ_SIG);
    hook_verdict();
    TEST_ASSERT_NOT_NULL(first);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(0U, first->poolNum_,
                                    "the stop event is not static");
}

/** @brief Take the one setting request the call posted, and check what it carries. */
static void expect_setting(uint16_t field, int32_t value)
{
    const QEvt * const e = take(AUDIO_SETTING_REQ_SIG);

    if ( NULL != e )
    {
        AudioSettingReqEvt const * const q = (AudioSettingReqEvt const *)e;

        if ( q->field != field )
        {
            s_hook_fault = "the setting wrote another field";
        }
        else if ( audio_setting_take(field) != value )
        {
            s_hook_fault = "the setting carried the wrong value";
        }
        else
        {
            /* Everything the request should be. */
        }
        QF_gc(e);
    }
}

TEST_CASE("kode_sys_audio_mute posts the output mute setting with 1 and 0",
          "[kode_audio]")
{
    audio_fresh();

    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_sys_audio_mute(true));
    expect_setting((uint16_t)KDRV_ES_OUT_MUTE, 1);
    hook_verdict();

    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_sys_audio_mute(false));
    expect_setting((uint16_t)KDRV_ES_OUT_MUTE, 0);
    hook_verdict();
}

#define SETTING_LOOP 64U        /**< Calls a loop on a setting makes.        */
#define SETTING_MIC_PERIOD 7U   /**< The microphone gains the loop walks through. */
#define SETTING_LAST_VOLUME 41U /**< The volume the loop ends on.            */
#define SETTING_LAST_MIC_DB 36U /**< The microphone gain the loop ends on.   */

TEST_CASE("64 volume, mic gain and mute calls queue one request each and keep the last value",
          "[kode_audio]")
{
    audio_fresh();

    for ( uint32_t i = 0U; SETTING_LOOP > i; i++ )
    {
        TEST_ASSERT_EQUAL_INT(KODE_OK, kode_sys_audio_volume((uint8_t)i));
        TEST_ASSERT_EQUAL_INT(KODE_OK, kode_sys_audio_mic_gain((uint8_t)(i % SETTING_MIC_PERIOD)));
        TEST_ASSERT_EQUAL_INT(KODE_OK, kode_sys_audio_mute((i % 2U) != 0U));
    }
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_sys_audio_volume(SETTING_LAST_VOLUME));
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_sys_audio_mic_gain(SETTING_LAST_MIC_DB));
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_sys_audio_mute(true));
    TEST_ASSERT_EQUAL_UINT32(3U, (uint32_t)uxQueueMessagesWaiting(AO_Audio->eQueue));

    expect_setting((uint16_t)KDRV_ES_VOL, (int32_t)SETTING_LAST_VOLUME);
    expect_setting((uint16_t)KDRV_ES_MIC_DB, (int32_t)SETTING_LAST_MIC_DB);
    expect_setting((uint16_t)KDRV_ES_OUT_MUTE, 1);
    hook_verdict();
    TEST_ASSERT_EQUAL_UINT32(0U, (uint32_t)uxQueueMessagesWaiting(AO_Audio->eQueue));

    /* Taken, the doors are open: the next call queues again. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, kode_sys_audio_volume(0U));
    TEST_ASSERT_EQUAL_UINT32(1U, (uint32_t)uxQueueMessagesWaiting(AO_Audio->eQueue));
    expect_setting((uint16_t)KDRV_ES_VOL, 0);
    hook_verdict();
}
