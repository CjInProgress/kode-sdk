/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_kdrv_es8311_reader.c
 * @brief The microphone's reader: what KDRV_ES8311_JOB_MIC puts in its ring and
 *        what kdrv_es8311_mic_read() hands out.
 *
 * The driver is the real source. The fake's receive half numbers its blocks, so
 * a frame says which block it came from. Nothing runs beside a case: the job
 * runs whole before the read, or inside the wait of one. These cases run after
 * the pins cases, which bring the driver up.
 */
#include <stdint.h>
#include <string.h>

#include "unity.h"

#include "fakes.h"
#include "kdrv_es8311.h"
#include "ktone.h"

/** @brief Blocks the first recording after an open throws away: ES_FRESH_REC_BLOCKS in kdrv_es8311.c. */
#define SKIP_BLOCKS   42U
/** @brief Blocks a case records, unless it says otherwise. */
#define FEW_BLOCKS    4U
/** @brief Their frames. */
#define FEW_FRAMES    (FEW_BLOCKS * KTONE_BLOCK_FRAMES)
/** @brief A read that has to wait waits this long, in milliseconds. */
#define SHORT_MS      20U
/** @brief A read that must not wait out its time is given this, in milliseconds. */
#define LONG_MS       2000U

static int16_t  s_out[KDRV_ES8311_MIC_FRAMES + KTONE_BLOCK_FRAMES]; /**< What a read fills. */
static uint32_t s_end_at;   /**< end_at(): the count of blocks the recording ends at. */

/** @brief End the recording once @c s_end_at blocks have been read. */
static void end_at(void)
{
    if ( s_end_at <= g_reads )
    {
        kdrv_es8311_mic_end();
    }
}

/** @brief The codec fails once @c s_end_at blocks have been read. */
static void fail_at(void)
{
    if ( s_end_at <= g_reads )
    {
        g_read_result = -1;
    }
}

/**
 * @brief Run one job with no buffer on the driver, as AO_Audio's worker would.
 * @param type The job.
 * @return What the driver answered.
 */
static kode_status_t job(kdrv_es8311_job_t type)
{
    kdrv_es8311_req_t req = { .type = type };

    return kdrv_es8311_run(&req);
}

/** @brief A codec just opened, whatever the case before left, and an empty log. */
static void codec_opened(void)
{
    (void)job(KDRV_ES8311_JOB_CLOSE);
    fake_reset();
    g_psram         = true;
    g_sem_wait_hook = NULL;
    (void)memset(s_out, 0, sizeof(s_out));
    TEST_ASSERT_EQUAL_INT(KODE_OK, job(KDRV_ES8311_JOB_OPEN));
}

/**
 * @brief Open the reader and record @p blocks blocks into its ring, then end it.
 * @param blocks How many blocks go in, the ones thrown away not counted.
 * @param skip   How many are thrown away first.
 * @return The recording's number.
 */
static uint32_t recorded(uint32_t blocks, uint32_t skip)
{
    uint32_t id;

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());
    id          = kdrv_es8311_mic_id();
    s_end_at    = g_reads + skip + blocks;
    g_read_hook = end_at;
    TEST_ASSERT_EQUAL_INT(KODE_OK, job(KDRV_ES8311_JOB_MIC));
    g_read_hook = NULL;
    return id;
}

TEST_CASE("the reader's first frame after an open is past the microphone's start-up step",
          "[kdrv_es8311][reader]")
{
    uint32_t id;
    size_t   got = 0U;

    codec_opened();
    id = recorded(FEW_BLOCKS, SKIP_BLOCKS);

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_read(id, s_out, FEW_FRAMES, 0U, &got));
    TEST_ASSERT_EQUAL_UINT((unsigned)FEW_FRAMES, (unsigned)got);
    TEST_ASSERT_EQUAL_INT16((int16_t)SKIP_BLOCKS, s_out[0]);
    TEST_ASSERT_EQUAL_INT16((int16_t)(SKIP_BLOCKS + FEW_BLOCKS - 1U), s_out[FEW_FRAMES - 1U]);
}

TEST_CASE("a second reader on the same open throws nothing away", "[kdrv_es8311][reader]")
{
    uint32_t before;
    uint32_t id;

    codec_opened();
    (void)recorded(FEW_BLOCKS, SKIP_BLOCKS);
    before = g_reads;
    id = recorded(FEW_BLOCKS, 0U);

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_read(id, s_out, FEW_FRAMES, 0U, NULL));
    TEST_ASSERT_EQUAL_INT16((int16_t)before, s_out[0]);
}

TEST_CASE("reads of any size hand out every frame once and in order", "[kdrv_es8311][reader]")
{
    static const size_t PIECE[] = { 1U, 255U, 256U, 300U, 212U };   /* FEW_FRAMES in all */
    uint32_t id;
    size_t   done = 0U;

    codec_opened();
    id = recorded(FEW_BLOCKS, SKIP_BLOCKS);

    for ( size_t i = 0U; (sizeof(PIECE) / sizeof(PIECE[0])) > i; ++i )
    {
        size_t got = 0U;

        TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_read(id, &s_out[done], PIECE[i], 0U, &got));
        TEST_ASSERT_EQUAL_UINT((unsigned)PIECE[i], (unsigned)got);
        done += got;
    }
    TEST_ASSERT_EQUAL_UINT((unsigned)FEW_FRAMES, (unsigned)done);
    for ( size_t f = 0U; FEW_FRAMES > f; ++f )
    {
        TEST_ASSERT_EQUAL_INT16((int16_t)(SKIP_BLOCKS + (f / KTONE_BLOCK_FRAMES)), s_out[f]);
    }
}

TEST_CASE("a recording its owner ends hands out what it holds and is then denied",
          "[kdrv_es8311][reader]")
{
    uint32_t id;
    size_t   got = 0U;

    codec_opened();
    id = recorded(FEW_BLOCKS, SKIP_BLOCKS);
    TEST_ASSERT_FALSE(kdrv_es8311_mic_on(id));

    TEST_ASSERT_EQUAL_INT(KODE_DENIED,
        kdrv_es8311_mic_read(id, s_out, FEW_FRAMES + 1U, LONG_MS, &got));
    TEST_ASSERT_EQUAL_UINT((unsigned)FEW_FRAMES, (unsigned)got);
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kdrv_es8311_mic_read(id, s_out, 1U, LONG_MS, &got));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)got);
}

/* What is read never has a hole: a reader that falls the whole ring behind
 * gets every frame up to there, and then that the recording ended. */
TEST_CASE("a full ring ends the recording and what it holds is still read",
          "[kdrv_es8311][reader]")
{
    uint32_t id;
    size_t   got = 0U;

    codec_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());
    id = kdrv_es8311_mic_id();
    TEST_ASSERT_EQUAL_INT(KODE_NO_RESOURCES, job(KDRV_ES8311_JOB_MIC));
    TEST_ASSERT_FALSE(kdrv_es8311_mic_on(id));

    TEST_ASSERT_EQUAL_INT(KODE_NO_RESOURCES,
        kdrv_es8311_mic_read(id, s_out, KDRV_ES8311_MIC_FRAMES + 1U, LONG_MS, &got));
    TEST_ASSERT_EQUAL_UINT((unsigned)KDRV_ES8311_MIC_FRAMES, (unsigned)got);
    for ( size_t f = 0U; KDRV_ES8311_MIC_FRAMES > f; ++f )
    {
        TEST_ASSERT_EQUAL_INT16((int16_t)(SKIP_BLOCKS + (f / KTONE_BLOCK_FRAMES)), s_out[f]);
    }
}

TEST_CASE("a codec that fails ends the recording and what it read is still handed out",
          "[kdrv_es8311][reader]")
{
    uint32_t id;
    size_t   got = 0U;

    codec_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());
    id          = kdrv_es8311_mic_id();
    s_end_at    = SKIP_BLOCKS + FEW_BLOCKS;
    g_read_hook = fail_at;
    TEST_ASSERT_EQUAL_INT(KODE_IO_ERROR, job(KDRV_ES8311_JOB_MIC));
    TEST_ASSERT_FALSE(kdrv_es8311_mic_on(id));

    TEST_ASSERT_EQUAL_INT(KODE_IO_ERROR,
        kdrv_es8311_mic_read(id, s_out, FEW_FRAMES + 1U, LONG_MS, &got));
    TEST_ASSERT_EQUAL_UINT((unsigned)FEW_FRAMES, (unsigned)got);
}

TEST_CASE("a closed codec ends the recording it was asked for", "[kdrv_es8311][reader]")
{
    uint32_t id;
    size_t   got = 1U;

    codec_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, job(KDRV_ES8311_JOB_CLOSE));
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());
    id = kdrv_es8311_mic_id();

    TEST_ASSERT_EQUAL_INT(KODE_DENIED, job(KDRV_ES8311_JOB_MIC));
    TEST_ASSERT_EQUAL_UINT32(0U, g_reads);
    TEST_ASSERT_FALSE(kdrv_es8311_mic_on(id));
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kdrv_es8311_mic_read(id, s_out, 1U, LONG_MS, &got));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)got);
}

TEST_CASE("a recording ended before its job reads nothing off the microphone",
          "[kdrv_es8311][reader]")
{
    uint32_t before;

    codec_opened();
    before = kdrv_es8311_mic_id();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());
    TEST_ASSERT_TRUE(kdrv_es8311_mic_on(kdrv_es8311_mic_id()));
    TEST_ASSERT_FALSE_MESSAGE(kdrv_es8311_mic_on(before), "that is the one before");
    kdrv_es8311_mic_end();

    TEST_ASSERT_FALSE(kdrv_es8311_mic_on(kdrv_es8311_mic_id()));
    TEST_ASSERT_EQUAL_INT(KODE_OK, job(KDRV_ES8311_JOB_MIC));
    TEST_ASSERT_EQUAL_UINT32(0U, g_reads);
}

TEST_CASE("a read nothing arrives for waits its time and says how much it got",
          "[kdrv_es8311][reader]")
{
    uint32_t id;
    size_t   got = 1U;

    codec_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());
    id = kdrv_es8311_mic_id();

    TEST_ASSERT_EQUAL_INT(KODE_TIMEOUT, kdrv_es8311_mic_read(id, s_out, 1U, 0U, &got));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)got);
    TEST_ASSERT_EQUAL_INT(KODE_TIMEOUT, kdrv_es8311_mic_read(id, s_out, 1U, SHORT_MS, NULL));
    TEST_ASSERT_TRUE_MESSAGE(kdrv_es8311_mic_on(id), "a read that runs out of time ends nothing");
    kdrv_es8311_mic_end();
}

/** @brief While the reader waits, the job runs and records FEW_BLOCKS blocks. */
static void blocks_arrive(void)
{
    g_sem_wait_hook = NULL;
    s_end_at        = g_reads + SKIP_BLOCKS + FEW_BLOCKS;
    g_read_hook     = end_at;
    (void)job(KDRV_ES8311_JOB_MIC);
    g_read_hook     = NULL;
}

TEST_CASE("a read that waits takes the frames that arrive meanwhile", "[kdrv_es8311][reader]")
{
    size_t got = 0U;

    codec_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());

    g_sem_wait_hook = blocks_arrive;
    TEST_ASSERT_EQUAL_INT(KODE_OK,
        kdrv_es8311_mic_read(kdrv_es8311_mic_id(), s_out, FEW_FRAMES, LONG_MS, &got));
    g_sem_wait_hook = NULL;
    TEST_ASSERT_EQUAL_UINT((unsigned)FEW_FRAMES, (unsigned)got);
    TEST_ASSERT_EQUAL_INT16((int16_t)(SKIP_BLOCKS + FEW_BLOCKS - 1U), s_out[FEW_FRAMES - 1U]);
}

/** @brief While the reader waits, the job brings FEW_BLOCKS more. */
static void rest_arrives(void)
{
    g_sem_wait_hook = NULL;
    s_end_at        = g_reads + FEW_BLOCKS;
    g_read_hook     = end_at;
    (void)job(KDRV_ES8311_JOB_MIC);
}

static uint32_t      s_split_id;    /**< read_midway(): the recording it reads.  */
static kode_status_t s_split_rc;    /**< What its read answered.                 */
static size_t        s_split_got;   /**< How many frames its read brought.       */

/** @brief With FEW_BLOCKS in the ring and one more on its way, read them and as many again. */
static void read_midway(void)
{
    if ( (SKIP_BLOCKS + FEW_BLOCKS) < g_reads )
    {
        g_read_hook     = NULL;
        g_sem_wait_hook = rest_arrives;
        s_split_rc = kdrv_es8311_mic_read(s_split_id, s_out, 2U * FEW_FRAMES, LONG_MS, &s_split_got);
    }
}

TEST_CASE("a read that takes its frames in two goes puts the second after the first", "[kdrv_es8311][reader]")
{
    codec_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());
    s_split_id  = kdrv_es8311_mic_id();
    s_split_rc  = KODE_ERROR;
    s_split_got = 0U;
    g_read_hook = read_midway;
    (void)job(KDRV_ES8311_JOB_MIC);
    g_read_hook = NULL;

    TEST_ASSERT_EQUAL_INT(KODE_OK, s_split_rc);
    TEST_ASSERT_EQUAL_UINT((unsigned)(2U * FEW_FRAMES), (unsigned)s_split_got);
    /* The block on its way while it read is not one of them. */
    TEST_ASSERT_EQUAL_INT16((int16_t)SKIP_BLOCKS, s_out[0]);
    TEST_ASSERT_EQUAL_INT16((int16_t)(SKIP_BLOCKS + FEW_BLOCKS - 1U), s_out[FEW_FRAMES - 1U]);
    TEST_ASSERT_EQUAL_INT16((int16_t)(SKIP_BLOCKS + FEW_BLOCKS + 1U), s_out[FEW_FRAMES]);
    TEST_ASSERT_EQUAL_INT16((int16_t)(SKIP_BLOCKS + (2U * FEW_BLOCKS)), s_out[(2U * FEW_FRAMES) - 1U]);
}

/* A reader that waits sleeps on the semaphore: without a signal it sits out its time. */
TEST_CASE("each block, the job's end and the owner's end let a waiting reader go", "[kdrv_es8311][reader]")
{
    codec_opened();
    (void)recorded(FEW_BLOCKS, SKIP_BLOCKS);
    TEST_ASSERT_EQUAL_UINT32(FEW_BLOCKS + 2U, g_sem_signals);

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());
    g_sem_signals = 0U;
    kdrv_es8311_mic_end();
    TEST_ASSERT_EQUAL_UINT32(1U, g_sem_signals);
}

TEST_CASE("the job's result says how many frames went in", "[kdrv_es8311][reader]")
{
    kdrv_es8311_result_t r;

    codec_opened();
    (void)recorded(FEW_BLOCKS, SKIP_BLOCKS);
    kdrv_es8311_result(&r);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)FEW_FRAMES, r.frames);
}

TEST_CASE("each recording has a number of its own and only its reader gets its frames",
          "[kdrv_es8311][reader]")
{
    uint32_t first;
    uint32_t second;
    size_t   got = 1U;

    codec_opened();
    first  = recorded(FEW_BLOCKS, SKIP_BLOCKS);
    second = recorded(FEW_BLOCKS, 0U);

    TEST_ASSERT_NOT_EQUAL_UINT32(0U, first);
    TEST_ASSERT_NOT_EQUAL_UINT32(0U, second);
    TEST_ASSERT_NOT_EQUAL_UINT32(first, second);
    TEST_ASSERT_FALSE(kdrv_es8311_mic_on(0U));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_es8311_mic_read(first, s_out, 1U, 0U, &got));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)got);
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, kdrv_es8311_mic_read(0U, s_out, 1U, 0U, &got));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)got);
    /* The second one is whole, and holds nothing of the first. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_read(second, s_out, FEW_FRAMES, 0U, &got));
    TEST_ASSERT_EQUAL_INT16((int16_t)(SKIP_BLOCKS + FEW_BLOCKS), s_out[0]);
}

/** @brief While the reader waits, its recording ends and the next one records. */
static void next_recording(void)
{
    g_sem_wait_hook = NULL;
    kdrv_es8311_mic_end();
    (void)recorded(FEW_BLOCKS, SKIP_BLOCKS);
}

TEST_CASE("a reader that waits never reads the next recording", "[kdrv_es8311][reader]")
{
    uint32_t id;
    size_t   got = 1U;

    codec_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());
    id = kdrv_es8311_mic_id();

    g_sem_wait_hook = next_recording;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_es8311_mic_read(id, s_out, FEW_FRAMES, LONG_MS, &got));
    g_sem_wait_hook = NULL;
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)got);
    TEST_ASSERT_EQUAL_INT16(0, s_out[0]);
}

TEST_CASE("the reader refuses nowhere to put the frames", "[kdrv_es8311][reader]")
{
    size_t got = 1U;

    codec_opened();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_es8311_mic_reset());

    TEST_ASSERT_EQUAL_INT(KODE_DENIED,
        kdrv_es8311_mic_read(kdrv_es8311_mic_id(), NULL, 1U, 0U, &got));
    TEST_ASSERT_EQUAL_UINT(0U, (unsigned)got);
    kdrv_es8311_mic_end();
}
