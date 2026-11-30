/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_console_display.c
 * @brief `display_info` and the mirror's verbs, from the wire.
 */
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#include "unity.h"

#include "qpc.h"

#include "Mockkdrv_display.h"

#include "ao_spy.h"
#include "fakes.h"
#include "kaos.h"
#include "kcli_proto.h"
#include "kode_log.h"
#include "kqp.h"
#include "kverbs.h"
#include "qf_support.h"
#include "owners_support.h"

/* The command watchdog, in QP ticks. Repeated rather than imported for the
 * same reason the other console files repeat it. */
#define CMD_TIMEOUT_TICKS  ((5000U * 100U) / 1000U)

static void console_up(void)
{
    qf_support_init();
    (void)ao_spy();
    ao_spy_drain();
    owners_up();
    if ( qf_support_claim_ao(AO_Console) )
    {
        Console_ctor();
        qf_support_give_queue(AO_Console);
        AO_Console->prio  = KODE_PRIO_CONSOLE;
        AO_Console->pthre = KODE_PRIO_CONSOLE;
        QActive_register_(AO_Console);
        QASM_INIT(AO_Console, (void *)0, 0U);
        qf_support_background(AO_Console);
    }
    /* Whatever an earlier file left in flight is timed out here, so every
     * case starts at an idle prompt. */
    (void)qf_support_tick(AO_Console, CMD_TIMEOUT_TICKS + 1U);
    fake_klog_reset();
}

static void type_line(const char *text)
{
    ConsoleLineEvt e;

    (void)memset(&e, 0, sizeof(e));
    e.super = (QEvt)QEVT_INITIALIZER(CONSOLE_LINE_SIG);
    e.src   = (uint8_t)KODE_CONSOLE_SRC_SERIAL;
    (void)snprintf(e.line, sizeof(e.line), "%s", text);
    QASM_DISPATCH(AO_Console, &e.super, 0U);
}

static bool replied(const char *needle)
{
    for ( unsigned i = 0U; fake_klog_count() > i; ++i )
    {
        const char * const l = fake_klog_line(i);
        if ( (NULL != l) && (strstr(l, needle) != NULL) )
        {
            return true;
        }
    }
    return false;
}

TEST_CASE("display_info prints the link counters", "[console_display]")
{
    kdrv_display_link_t link;

    console_up();
    Mockkdrv_display_Init();
    kdrv_display_video_expected_IgnoreAndReturn(false);
    kdrv_display_link_Ignore();
    kdrv_display_recoveries_IgnoreAndReturn(0U);
    kdrv_display_recoveries_set_Ignore();
    (void)memset(&link, 0, sizeof(link));
    link.frames    = 594U;
    link.underruns = 3U;
    link.dpi       = 1U;
    link.phy       = 2U;
    link.st0       = 0x00010000U;
    link.st1       = 0x00080000U;
    link.missed    = 4U;
    kdrv_display_link_ExpectAnyArgs();
    kdrv_display_link_ReturnThruPtr_out(&link);

    type_line("display_info");
    TEST_ASSERT_TRUE(replied(">|display frames=594 underruns=3 dpi=1 ack=0 "
                             "phy=2 other=0 st0=0x00010000 st1=0x00080000 "
                             "missed=4"));
    TEST_ASSERT_TRUE(replied(">ok"));
    Mockkdrv_display_Verify();
    Mockkdrv_display_Destroy();
}

TEST_CASE("display_info prints zeros on a link that has seen nothing",
          "[console_display]")
{
    kdrv_display_link_t link;

    console_up();
    Mockkdrv_display_Init();
    kdrv_display_video_expected_IgnoreAndReturn(false);
    kdrv_display_link_Ignore();
    kdrv_display_recoveries_IgnoreAndReturn(0U);
    kdrv_display_recoveries_set_Ignore();
    (void)memset(&link, 0, sizeof(link));
    kdrv_display_link_ExpectAnyArgs();
    kdrv_display_link_ReturnThruPtr_out(&link);

    type_line("display_info");
    TEST_ASSERT_TRUE(replied(">|display frames=0 underruns=0 dpi=0 ack=0 "
                             "phy=0 other=0 st0=0x00000000 st1=0x00000000 "
                             "missed=0"));
    TEST_ASSERT_TRUE(replied(">ok"));
    Mockkdrv_display_Verify();
    Mockkdrv_display_Destroy();
}

/* ---- The mirror's verbs ------------------------------------------------------
 * AO_Display and AO_Net are mailboxes here: what the verbs ask is read off
 * their queues, and the answers are handed to the console as those AOs give them.
 */

/** @brief What AO_Display was asked since the last look. */
typedef struct {
    unsigned       starts;  /**< DISPLAY_MIRROR_START_SIG found.     */
    unsigned       stops;   /**< DISPLAY_MIRROR_STOP_SIG found.      */
    unsigned       infos;   /**< DISPLAY_MIRROR_INFO_REQ_SIG found.  */
    MirrorStartEvt start;   /**< A copy of the last start.           */
} display_box_t;

/** @brief What AO_Net was asked of the mirror since the last look. */
typedef struct {
    unsigned        reqs;   /**< NET_MIRROR_REQ_SIG found.           */
    unsigned        stops;  /**< NET_MIRROR_STOP_SIG found.          */
    unsigned        infos;  /**< NET_MIRROR_INFO_REQ_SIG found.      */
    NetMirrorReqEvt req;    /**< A copy of the last order.           */
    uint8_t         why;    /**< The last stop's reason.             */
    const QActive  *who;    /**< Whom the last info request names.   */
} net_box_t;

static display_box_t display_box(void)
{
    display_box_t out;
    const QEvt   *e = NULL;

    (void)memset(&out, 0, sizeof(out));
    qf_support_give_queue(AO_Display);
    while ( xQueueReceive(AO_Display->eQueue, &e, 0U) == pdTRUE )
    {
        if ( (QSignal)DISPLAY_MIRROR_START_SIG == e->sig )
        {
            (void)memcpy(&out.start, e, sizeof(out.start));
            out.starts++;
        }
        else if ( (QSignal)DISPLAY_MIRROR_STOP_SIG == e->sig )
        {
            out.stops++;
        }
        else if ( (QSignal)DISPLAY_MIRROR_INFO_REQ_SIG == e->sig )
        {
            out.infos++;
        }
        else
        {
            /* Not the mirror's. */
        }
        QF_gc(e);
    }
    return out;
}

static net_box_t net_box(void)
{
    net_box_t   out;
    const QEvt *e = NULL;

    (void)memset(&out, 0, sizeof(out));
    qf_support_give_queue(AO_Net);
    while ( xQueueReceive(AO_Net->eQueue, &e, 0U) == pdTRUE )
    {
        if ( (QSignal)NET_MIRROR_REQ_SIG == e->sig )
        {
            (void)memcpy(&out.req, e, sizeof(out.req));
            out.reqs++;
        }
        else if ( (QSignal)NET_MIRROR_STOP_SIG == e->sig )
        {
            out.why = Q_EVT_CAST(NetMirrorStopEvt)->why;
            out.stops++;
        }
        else if ( (QSignal)NET_MIRROR_INFO_REQ_SIG == e->sig )
        {
            out.who = Q_EVT_CAST(NetMirrorInfoReqEvt)->who;
            out.infos++;
        }
        else
        {
            /* Not the mirror's. */
        }
        QF_gc(e);
    }
    return out;
}

static void mirror_up(void)
{
    const QEvt *e = NULL;

    console_up();
    (void)display_box();
    /* AO_Net's doors post with a margin. */
    qf_support_margin_queue(AO_Net);
    /* A line from the scheduler ends at AO_Scheduler. */
    qf_support_margin_queue(AO_Scheduler);
    while ( xQueueReceive(AO_Scheduler->eQueue, &e, 0U) == pdTRUE )
    {
        QF_gc(e);
    }
    fake_neighbours_reset();
    fake_klog_reset();
}

static void type_from(uint8_t src, const char *text)
{
    ConsoleLineEvt e;

    (void)memset(&e, 0, sizeof(e));
    e.super = (QEvt)QEVT_INITIALIZER(CONSOLE_LINE_SIG);
    e.src   = src;
    (void)snprintf(e.line, sizeof(e.line), "%s", text);
    QASM_DISPATCH(AO_Console, &e.super, 0U);
}

/** @brief Captured line @p idx without its newline; "" past the last. */
static const char *said(unsigned idx)
{
    static char        text[KODE_LOG_LINE_MAX + 2U];
    const char * const l = fake_klog_line(idx);

    text[0] = '\0';
    if ( NULL != l )
    {
        (void)snprintf(text, sizeof(text), "%s", l);
    }
    text[strcspn(text, "\r\n")] = '\0';
    return text;
}

/** @brief The captured line that is exactly @p text: its place, or -1. */
static int line_at(const char *text)
{
    int at = -1;

    for ( unsigned i = 0U; (fake_klog_count() > i) && (0 > at); ++i )
    {
        if ( strcmp(said(i), text) == 0 )
        {
            at = (int)i;
        }
    }
    return at;
}

/** @brief The console said exactly @p text, and nothing else. */
static void assert_only(const char *text, const char *line)
{
    TEST_ASSERT_EQUAL_UINT_MESSAGE(1U, fake_klog_count(), line);
    TEST_ASSERT_EQUAL_STRING_MESSAGE(text, said(0U), line);
}

/** @brief Hand the console AO_Display's answer to mirror_info, the mirror off. */
static void display_info_answer(void)
{
    MirrorInfoEvt m;

    (void)memset(&m, 0, sizeof(m));
    m.super   = (QEvt)QEVT_INITIALIZER(DISPLAY_MIRROR_INFO_SIG);
    m.scale   = 2U;
    m.quality = 70U;
    m.window  = 4U;
    m.sent    = 31U;
    m.stalls  = 1U;
    QASM_DISPATCH(AO_Console, &m.super, 0U);
}

#define MIRROR_RECORD  ">|mirror=off paused=off scale=2 q=70 window=4 in_flight=0 sent=31 stalls=1"

TEST_CASE("mirror_start's help prints no default scale", "[console][mirror]")
{
    const kverb_t *row;

    mirror_up();
    row = kverbs_find("mirror_start", NULL);
    TEST_ASSERT_NOT_NULL(row);
    TEST_ASSERT_EQUAL_UINT8(5U, row->n_args);
    TEST_ASSERT_EQUAL_STRING("scale", row->args[0].key);
    TEST_ASSERT_NULL(row->args[0].def);
    TEST_ASSERT_EQUAL_STRING("q", row->args[1].key);
    TEST_ASSERT_EQUAL_STRING("70", row->args[1].def);
    TEST_ASSERT_EQUAL_STRING("dst", row->args[2].key);
    TEST_ASSERT_EQUAL_STRING("console", row->args[2].def);
    TEST_ASSERT_EQUAL_STRING("console", row->args[2].enums[0]);
}

TEST_CASE("the console's mirror takes neither token nor secs", "[console][mirror]")
{
    static const struct {
        const char *line;
        const char *want;
    } BAD[] = {
        { "mirror_start token=\"a\"",             ">err code=3 msg=token" },
        { "mirror_start dst=console token=\"a\"", ">err code=3 msg=token" },
        { "mirror_start secs=5 token=\"a\"",      ">err code=3 msg=token" },
        { "mirror_start secs=5",                  ">err code=3 msg=secs" },
        { "mirror_start dst=console secs=5",      ">err code=3 msg=secs" },
    };
    static const uint8_t SOURCES[] = {
        (uint8_t)KODE_CONSOLE_SRC_SERIAL, (uint8_t)KODE_CONSOLE_SRC_BLE,
        (uint8_t)KODE_CONSOLE_SRC_NET,
    };

    /* From NET too: the refusal is the key's, not the source's. */
    mirror_up();
    for ( unsigned s = 0U; (sizeof(SOURCES) / sizeof(SOURCES[0])) > s; ++s )
    {
        for ( unsigned i = 0U; (sizeof(BAD) / sizeof(BAD[0])) > i; ++i )
        {
            fake_klog_reset();
            type_from(SOURCES[s], BAD[i].line);
            assert_only(BAD[i].want, BAD[i].line);
            TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, display_box().starts, BAD[i].line);
            TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, net_box().stops, BAD[i].line);
        }
    }
}

#if CONFIG_KODEOS_MIRROR_HTTP

/** @brief A token as long as the contract allows. */
#define MIRROR_TOKEN_LONGEST  128U

/** @brief Hand the console AO_Net's answer to a mirror_start. */
static void mirror_answer(kmirror_result_t result, uint8_t scale, uint8_t quality, uint16_t secs)
{
    NetMirrorRspEvt r;

    (void)memset(&r, 0, sizeof(r));
    r.super   = (QEvt)QEVT_INITIALIZER(NET_MIRROR_RSP_SIG);
    r.result  = (uint8_t)result;
    r.scale   = scale;
    r.quality = quality;
    r.secs    = secs;
    QASM_DISPATCH(AO_Console, &r.super, 0U);
}

/** @brief Hand the console AO_Net's answer to mirror_info. */
static void net_info_answer(kmirror_state_t state, uint32_t left_s, kmirror_why_t why)
{
    NetMirrorInfoEvt i;

    (void)memset(&i, 0, sizeof(i));
    i.super   = (QEvt)QEVT_INITIALIZER(NET_MIRROR_INFO_SIG);
    i.state   = (uint8_t)state;
    i.why     = (uint8_t)why;
    i.frames  = 812U;
    i.bytes   = 19633920U;
    i.fps_x10 = 96U;
    i.left_s  = left_s;
    QASM_DISPATCH(AO_Console, &i.super, 0U);
}

/** @brief The console takes a new line: nothing is in flight. */
static void assert_free(void)
{
    fake_klog_reset();
    type_line("ping");
    TEST_ASSERT_TRUE_MESSAGE(0 <= line_at(">ok"), "the console is still busy");
}

TEST_CASE("mirror_start over HTTP asks AO_Net and answers what it took", "[console][mirror]")
{
    net_box_t n;

    mirror_up();
    type_line("mirror_start dst=http token=\"Ab-3_\"");
    n = net_box();
    TEST_ASSERT_EQUAL_UINT(1U, n.reqs);
    TEST_ASSERT_EQUAL_UINT(0U, n.stops);
    TEST_ASSERT_TRUE(AO_Console == n.req.who);
    TEST_ASSERT_EQUAL_STRING("Ab-3_", n.req.token);
    TEST_ASSERT_EQUAL_UINT8(1U, n.req.scale);
    TEST_ASSERT_EQUAL_UINT8(70U, n.req.quality);
    TEST_ASSERT_EQUAL_UINT16(300U, n.req.secs);
    TEST_ASSERT_EQUAL_UINT(0U, display_box().starts);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, fake_klog_count(), "answered before AO_Net did");

    mirror_answer(KMIRROR_R_OK, 1U, 70U, 300U);
    TEST_ASSERT_EQUAL_UINT(2U, fake_klog_count());
    TEST_ASSERT_EQUAL_STRING(">|mirror dst=http scale=1 q=70 secs=300", said(0U));
    TEST_ASSERT_EQUAL_STRING(">ok", said(1U));
    assert_free();

    fake_klog_reset();
    type_line("mirror_start dst=http token=\"a\" scale=2 q=90 secs=3600");
    n = net_box();
    TEST_ASSERT_EQUAL_UINT(1U, n.reqs);
    TEST_ASSERT_EQUAL_UINT8(2U, n.req.scale);
    TEST_ASSERT_EQUAL_UINT8(70U, n.req.quality);
    TEST_ASSERT_EQUAL_UINT16(3600U, n.req.secs);
    mirror_answer(KMIRROR_R_OK, 2U, 70U, 3600U);
    TEST_ASSERT_TRUE(0 <= line_at(">|mirror dst=http scale=2 q=70 secs=3600"));

    /* A quality under the limit is handed on as it is, and the longest token whole. */
    {
        char token[MIRROR_TOKEN_LONGEST + 1U];
        char line[sizeof("mirror_start dst=http q=41 secs=1 token=\"\"") + MIRROR_TOKEN_LONGEST];

        (void)memset(token, 'a', MIRROR_TOKEN_LONGEST);
        token[MIRROR_TOKEN_LONGEST] = '\0';
        (void)snprintf(line, sizeof(line), "mirror_start dst=http q=41 secs=1 token=\"%s\"", token);
        type_line(line);
        n = net_box();
        TEST_ASSERT_EQUAL_UINT(1U, n.reqs);
        TEST_ASSERT_EQUAL_STRING(token, n.req.token);
        TEST_ASSERT_EQUAL_UINT8(41U, n.req.quality);
        TEST_ASSERT_EQUAL_UINT16(1U, n.req.secs);
        mirror_answer(KMIRROR_R_OK, 1U, 41U, 1U);
    }
    assert_free();
}

TEST_CASE("mirror_start over HTTP runs from every source", "[console][mirror]")
{
    static const uint8_t SOURCES[] = {
        (uint8_t)KODE_CONSOLE_SRC_NET, (uint8_t)KODE_CONSOLE_SRC_SCHED,
        (uint8_t)KODE_CONSOLE_SRC_BLE, (uint8_t)KODE_CONSOLE_SRC_SERIAL,
    };

    mirror_up();
    for ( unsigned i = 0U; (sizeof(SOURCES) / sizeof(SOURCES[0])) > i; ++i )
    {
        fake_klog_reset();
        type_from(SOURCES[i], "mirror_start dst=http token=\"t\"");
        TEST_ASSERT_FALSE(replied(">err"));
        TEST_ASSERT_EQUAL_UINT(1U, net_box().reqs);
        mirror_answer(KMIRROR_R_OK, 1U, 70U, 300U);
        TEST_ASSERT_TRUE(replied(">ok"));
    }
}

TEST_CASE("mirror_start over HTTP is refused whole", "[console][mirror]")
{
    static const struct {
        const char *line;
        const char *want;
    } BAD[] = {
        { "mirror_start dst=http",                        ">err code=2 msg=token" },
        { "mirror_start dst=http secs=5",                 ">err code=2 msg=token" },
        { "mirror_start dst=http token=\"\"",             ">err code=3 msg=token" },
        { "mirror_start dst=http token=\"a/b\"",          ">err code=3 msg=token" },
        { "mirror_start dst=http token=\"a\" secs=0",     ">err code=3 msg=secs" },
        { "mirror_start dst=http token=\"a\" secs=3601",  ">err code=3 msg=secs" },
    };
    char long_token[MIRROR_TOKEN_LONGEST + 2U];
    char line[sizeof("mirror_start dst=http token=\"\"") + MIRROR_TOKEN_LONGEST + 1U];

    mirror_up();
    for ( unsigned i = 0U; (sizeof(BAD) / sizeof(BAD[0])) > i; ++i )
    {
        fake_klog_reset();
        type_line(BAD[i].line);
        assert_only(BAD[i].want, BAD[i].line);
        TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, net_box().reqs, BAD[i].line);
    }

    (void)memset(long_token, 'a', MIRROR_TOKEN_LONGEST + 1U);
    long_token[MIRROR_TOKEN_LONGEST + 1U] = '\0';
    (void)snprintf(line, sizeof(line), "mirror_start dst=http token=\"%s\"", long_token);
    fake_klog_reset();
    type_line(line);
    assert_only(">err code=3 msg=token", "129 characters");
    TEST_ASSERT_EQUAL_UINT(0U, net_box().reqs);

    fake_klog_reset();
    type_line("mirror_start dst=http token=\"a\"");
    TEST_ASSERT_EQUAL_UINT(1U, net_box().reqs);
    mirror_answer(KMIRROR_R_CHANNEL, 0U, 0U, 0U);
    assert_only(">err code=5 msg=channel", "no channel");
    assert_free();

    fake_klog_reset();
    type_line("mirror_start dst=http token=\"a\"");
    TEST_ASSERT_EQUAL_UINT(1U, net_box().reqs);
    mirror_answer(KMIRROR_R_BUSY, 0U, 0U, 0U);
    assert_only(">err code=4 msg=busy", "busy");
    assert_free();
}

TEST_CASE("an answer no mirror_start waits for is ignored", "[console][mirror]")
{
    mirror_up();
    mirror_answer(KMIRROR_R_OK, 1U, 70U, 300U);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, fake_klog_count(), "nothing was in flight");

    /* One AO_Net gave after the console stopped waiting: mirror_info holds it now. */
    type_line("mirror_start dst=http token=\"a\"");
    (void)qf_support_tick(AO_Console, CMD_TIMEOUT_TICKS + 1U);
    TEST_ASSERT_TRUE(0 <= line_at(">err code=6 msg=mirror_start"));
    fake_klog_reset();
    type_line("mirror_info");
    mirror_answer(KMIRROR_R_OK, 1U, 70U, 300U);
    net_info_answer(KMIRROR_S_IDLE, 0U, KMIRROR_W_NONE);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, fake_klog_count(), "mirror_info waits for AO_Display");
    display_info_answer();
    display_info_answer();
    mirror_answer(KMIRROR_R_OK, 1U, 70U, 300U);
    assert_only(MIRROR_RECORD, "mirror_info waits for AO_Net");
    net_info_answer(KMIRROR_S_IDLE, 0U, KMIRROR_W_NONE);
    TEST_ASSERT_EQUAL_UINT(3U, fake_klog_count());
    (void)net_box();
    (void)display_box();
    assert_free();
}

TEST_CASE("a console mirror ends the HTTP one, and is as it was", "[console][mirror]")
{
    display_box_t d;
    net_box_t     n;

    mirror_up();
    type_line("mirror_start");
    d = display_box();
    n = net_box();
    TEST_ASSERT_EQUAL_UINT(1U, d.starts);
    TEST_ASSERT_EQUAL_UINT8(2U, d.start.scale);
    TEST_ASSERT_EQUAL_UINT8(70U, d.start.quality);
    TEST_ASSERT_EQUAL_UINT(1U, n.stops);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)KMIRROR_W_REPLACED, n.why);
    TEST_ASSERT_EQUAL_UINT(0U, n.reqs);
    assert_only(">ok", "mirror_start");

    /* The console hands `q` on as it is. */
    fake_klog_reset();
    type_line("mirror_start dst=console scale=1 q=100");
    d = display_box();
    n = net_box();
    TEST_ASSERT_EQUAL_UINT(1U, d.starts);
    TEST_ASSERT_EQUAL_UINT8(1U, d.start.scale);
    TEST_ASSERT_EQUAL_UINT8(100U, d.start.quality);
    TEST_ASSERT_EQUAL_UINT(1U, n.stops);
    assert_only(">ok", "mirror_start dst=console");

    fake_klog_reset();
    type_from((uint8_t)KODE_CONSOLE_SRC_NET, "mirror_start");
    assert_only(">err code=5 msg=net", "from NET");
    TEST_ASSERT_EQUAL_UINT(0U, display_box().starts);
    TEST_ASSERT_EQUAL_UINT(0U, net_box().stops);
}

TEST_CASE("mirror_stop ends both", "[console][mirror]")
{
    net_box_t n;

    mirror_up();
    type_line("mirror_stop");
    n = net_box();
    TEST_ASSERT_EQUAL_UINT(1U, display_box().stops);
    TEST_ASSERT_EQUAL_UINT(1U, n.stops);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)KMIRROR_W_STOPPED, n.why);
    assert_only(">ok", "mirror_stop");
}

TEST_CASE("mirror_stop from the Kode channel ends the stream", "[console][mirror]")
{
    net_box_t n;

    mirror_up();
    type_from((uint8_t)KODE_CONSOLE_SRC_NET, "mirror_stop");
    n = net_box();
    TEST_ASSERT_EQUAL_UINT(1U, n.stops);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)KMIRROR_W_STOPPED, n.why);
    TEST_ASSERT_EQUAL_UINT(1U, display_box().stops);
    assert_only(">ok", "mirror_stop from NET");
}

TEST_CASE("mirror_info is the console's record, then HTTP's, then ok", "[console][mirror]")
{
    net_box_t n;

    mirror_up();
    type_line("mirror_info");
    TEST_ASSERT_EQUAL_UINT(1U, display_box().infos);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, net_box().infos, "AO_Net is asked second");
    display_info_answer();
    assert_only(MIRROR_RECORD, "the console's record");
    n = net_box();
    TEST_ASSERT_EQUAL_UINT(1U, n.infos);
    TEST_ASSERT_TRUE(AO_Console == n.who);
    net_info_answer(KMIRROR_S_RUNNING, 212U, KMIRROR_W_NONE);
    TEST_ASSERT_EQUAL_UINT(3U, fake_klog_count());
    TEST_ASSERT_EQUAL_STRING(">|mirror dst=http state=running frames=812 bytes=19633920 "
                             "fps=9.6 left_s=212 why=-", said(1U));
    TEST_ASSERT_EQUAL_STRING(">ok", said(2U));
    assert_free();

    fake_klog_reset();
    type_line("mirror_info");
    display_info_answer();
    net_info_answer(KMIRROR_S_IDLE, 0U, KMIRROR_W_STOPPED);
    TEST_ASSERT_EQUAL_STRING(">|mirror dst=http state=idle frames=812 bytes=19633920 "
                             "fps=9.6 left_s=0 why=stopped", said(1U));
    TEST_ASSERT_EQUAL_STRING(">ok", said(2U));

    fake_klog_reset();
    type_line("mirror_info");
    display_info_answer();
    net_info_answer(KMIRROR_S_OPENING, 300U, KMIRROR_W_NONE);
    TEST_ASSERT_TRUE(0 <= line_at(">|mirror dst=http state=opening frames=812 bytes=19633920 "
                                  "fps=9.6 left_s=300 why=-"));
    (void)net_box();
    (void)display_box();
    assert_free();
}

TEST_CASE("with no AO_Net the mirror's verbs are the console's alone", "[console][mirror]")
{
    mirror_up();
    fake_kaos_absent(&kaos_net_start);
    type_line("mirror_start dst=http token=\"t\"");
    assert_only(">err code=5 msg=absent", "mirror_start dst=http");

    fake_klog_reset();
    type_line("mirror_start");
    assert_only(">ok", "mirror_start");
    TEST_ASSERT_EQUAL_UINT(1U, display_box().starts);

    fake_klog_reset();
    type_line("mirror_stop");
    assert_only(">ok", "mirror_stop");
    TEST_ASSERT_EQUAL_UINT(1U, display_box().stops);

    fake_klog_reset();
    type_line("mirror_info");
    display_info_answer();
    TEST_ASSERT_EQUAL_UINT(2U, fake_klog_count());
    TEST_ASSERT_EQUAL_STRING(MIRROR_RECORD, said(0U));
    TEST_ASSERT_EQUAL_STRING(">ok", said(1U));
    {
        net_box_t const n = net_box();

        TEST_ASSERT_EQUAL_UINT(0U, n.reqs + n.stops + n.infos);
    }
    (void)display_box();
    assert_free();
    fake_kaos_linked_reset();
}

TEST_CASE("the order's token is in no log line", "[console][mirror]")
{
    static const char *const REFUSED[] = {
        "mirror_start dst=http token=\"Ab-3_/x\"",
        "mirror_start dst=http token=\"Ab-3_",
        "mirror_start dst=http token=Ab-3_",
        "mirror_start dst=http token=\"Ab-3_\" secs=0",
        "mirror_start dst=console token=\"Ab-3_\"",
        "mirror_start dst=http token=\"Ab-3_\" token=\"Ab-3_\"",
    };

    mirror_up();
    kode_log_set_level(NULL, KODE_LOG_DEBUG);
    type_line("mirror_start dst=http token=\"Ab-3_\"");
    mirror_answer(KMIRROR_R_OK, 1U, 70U, 300U);
    TEST_ASSERT_TRUE(0 <= line_at(">|mirror dst=http scale=1 q=70 secs=300"));
    for ( unsigned i = 0U; (sizeof(REFUSED) / sizeof(REFUSED[0])) > i; ++i )
    {
        type_line(REFUSED[i]);
    }
    type_line("mirror_start dst=http token=\"Ab-3_\"");
    mirror_answer(KMIRROR_R_CHANNEL, 0U, 0U, 0U);
    kode_log_set_level(NULL, kode_log_build_level());
    TEST_ASSERT_TRUE(0 <= line_at(">err code=3 msg=token"));
    TEST_ASSERT_TRUE(0 <= line_at(">err code=5 msg=channel"));
    TEST_ASSERT_FALSE(replied("Ab-3_"));
    (void)net_box();
}

/* ---- AO_Net has no room ---- */

#define MIRROR_BUSY  ">err code=4 msg=busy"

/** @brief The slots AO_Net's queue has free when a verb finds no room: what the
 *         doors leave to others, and none at all. */
static const uint_fast16_t MIRROR_ROOM[] = { KQP_NET_CMD_MARGIN, 0U };

#define MIRROR_ROOMS  (sizeof(MIRROR_ROOM) / sizeof(MIRROR_ROOM[0]))

/** @brief Fill AO_Net's queue until a post that leaves @p room slots free is refused. */
static void net_fill(uint_fast16_t room)
{
    static const QEvt filler = QEVT_INITIALIZER(NET_SHOT_RSP_SIG);

    qf_support_margin_queue(AO_Net);
    if ( 0U == room )
    {
        TEST_ASSERT_TRUE_MESSAGE(qf_support_queue_stuff(AO_Net, &filler), "the queue never filled");
    }
    else
    {
        while ( QACTIVE_POST_X(AO_Net, &filler, room, NULL) )
        {
            /* Again. */
        }
    }
    TEST_ASSERT_EQUAL_UINT((unsigned)room, (unsigned)uxQueueSpacesAvailable(AO_Net->eQueue));
    fake_klog_reset();
}

/** @brief Nothing of the mirror's reached AO_Net; empties its queue. */
static void assert_net_unasked(void)
{
    net_box_t const n = net_box();

    TEST_ASSERT_EQUAL_UINT(0U, n.reqs);
    TEST_ASSERT_EQUAL_UINT(0U, n.stops);
    TEST_ASSERT_EQUAL_UINT(0U, n.infos);
}

TEST_CASE("mirror_start over HTTP is busy when AO_Net has no room", "[console][mirror]")
{
    mirror_up();
    for ( unsigned i = 0U; MIRROR_ROOMS > i; ++i )
    {
        net_fill(MIRROR_ROOM[i]);
        type_line("mirror_start dst=http token=\"t\"");
        assert_only(MIRROR_BUSY, "mirror_start dst=http");
        assert_net_unasked();
        TEST_ASSERT_EQUAL_UINT(0U, display_box().starts);
        assert_free();
    }
}

TEST_CASE("the console's mirror is busy, and not started, when AO_Net has no room",
          "[console][mirror]")
{
    mirror_up();
    for ( unsigned i = 0U; MIRROR_ROOMS > i; ++i )
    {
        net_fill(MIRROR_ROOM[i]);
        type_line("mirror_start");
        assert_only(MIRROR_BUSY, "mirror_start");
        assert_net_unasked();
        TEST_ASSERT_EQUAL_UINT(0U, display_box().starts);
        assert_free();
    }
}

TEST_CASE("mirror_stop ends the console's and is busy when AO_Net has no room",
          "[console][mirror]")
{
    mirror_up();
    for ( unsigned i = 0U; MIRROR_ROOMS > i; ++i )
    {
        net_fill(MIRROR_ROOM[i]);
        type_line("mirror_stop");
        assert_only(MIRROR_BUSY, "mirror_stop");
        assert_net_unasked();
        TEST_ASSERT_EQUAL_UINT(1U, display_box().stops);
        assert_free();
    }
}

TEST_CASE("mirror_info is the console's record, then busy, when AO_Net has no room",
          "[console][mirror]")
{
    mirror_up();
    for ( unsigned i = 0U; MIRROR_ROOMS > i; ++i )
    {
        net_fill(MIRROR_ROOM[i]);
        type_line("mirror_info");
        TEST_ASSERT_EQUAL_UINT(1U, display_box().infos);
        display_info_answer();
        TEST_ASSERT_EQUAL_UINT(2U, fake_klog_count());
        TEST_ASSERT_EQUAL_STRING(MIRROR_RECORD, said(0U));
        TEST_ASSERT_EQUAL_STRING(MIRROR_BUSY, said(1U));
        assert_net_unasked();
        assert_free();
    }
}

/** @brief More events than any pool holds. */
#define MIRROR_DRY_MAX  256U

TEST_CASE("a stop that finds no event is busy, and starts no console mirror",
          "[console][mirror]")
{
    static NetMirrorStopEvt *held[MIRROR_DRY_MAX];
    uint32_t                 n    = 0U;
    bool                     stop;
    bool                     start;

    mirror_up();
    held[0] = Q_NEW_X(NetMirrorStopEvt, 0U, NET_MIRROR_STOP_SIG);
    while ( ((MIRROR_DRY_MAX - 1U) > n) && (NULL != held[n]) )
    {
        n++;
        held[n] = Q_NEW_X(NetMirrorStopEvt, 0U, NET_MIRROR_STOP_SIG);
    }
    fake_klog_reset();
    type_line("mirror_stop");
    stop = (0 <= line_at(MIRROR_BUSY));
    fake_klog_reset();
    type_line("mirror_start");
    start = (0 <= line_at(MIRROR_BUSY));
    for ( uint32_t i = 0U; n > i; ++i )
    {
        QF_gc(&held[i]->super);
    }
    TEST_ASSERT_NULL_MESSAGE(held[n], "the pool never ran dry");
    TEST_ASSERT_TRUE(stop);
    TEST_ASSERT_TRUE(start);
    assert_net_unasked();
    {
        display_box_t const d = display_box();

        TEST_ASSERT_EQUAL_UINT(1U, d.stops);
        TEST_ASSERT_EQUAL_UINT(0U, d.starts);
    }
    assert_free();
}

#endif /* CONFIG_KODEOS_MIRROR_HTTP */
