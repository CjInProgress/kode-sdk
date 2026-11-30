/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_kdrv_net_feed.c
 * @brief kdrv_net's feed: one request whose body goes out in parts, over
 *        three jobs.
 *
 * esp_http_client is a mock that writes what would go out to a buffer, and the
 * socket behind it is one end of a socketpair(): the peek is a real recv(), and
 * the case is the server at the other end.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "unity.h"

#include "Mockesp_http_client.h"

#include "kdrv_net.h"
#include "khal_time.h"
#include "host_spies.h"
#include "time_stub.h"

#define FEED_HOST     "mirror.example.invalid"              /**< The service.              */
#define FEED_PATH     "/kodes/X/m/S3cretToken"              /**< Never in a line.          */
#define FEED_URL      "https://" FEED_HOST FEED_PATH        /**< The feed's URL.           */
#define FEED_TYPE     "multipart/x-mixed-replace; boundary=b" /**< The feed's type.        */
#define FEED_BEARER   "jwt.of.the.session"                  /**< Never in a line.          */
#define FEED_HEAD     "--b\r\nContent-Length: 1\r\n\r\n"    /**< What goes before a body.  */
#define FEED_TAIL     "\r\n"                                /**< What goes after it.       */
#define OTHER_URL     "https://api.example.invalid/shots/up" /**< A picture's URL.         */
#define OTHER_TYPE    "image/jpeg"                          /**< Its type.                 */
#define OTHER_BEARER  "jwt.of.a.picture"                    /**< Its bearer.               */
#define OTHER_LEN     300U                                  /**< Its bytes.                */

/** @brief The largest part: the PUT's largest body, its head and its tail. */
#define FEED_PART_MAX (KDRV_NET_PUT_MAX + KDRV_NET_FEED_EXTRA_MAX)

/** @brief The most an answer's headers are waited for once a byte came. */
#define FEED_LOOK_MS  200U

/** @brief The most the end of a healthy request may wait. */
#define FEED_END_MS   1000U

/** @brief When every case starts. */
#define FEED_T0_MS    5000U

/** @brief What the mocked client saw, and what it is told to do. */
static struct {
    /* The feed's client. */
    http_event_handle_cb handler;
    unsigned       inits;
    unsigned       opens;
    unsigned       closes;
    unsigned       cleanups;
    unsigned       fetches;
    unsigned       begins;
    unsigned       writes;
    unsigned       ends;
    int            begin_len;
    int            method;
    int            open_len;
    bool           no_redirect;
    bool           bundle;
    int            first_timeout_ms;
    char           url[KDRV_NET_PUT_URL_MAX];
    char           type[KDRV_NET_PUT_TYPE_MAX];
    char           auth[KDRV_NET_AUTH_MAX];
    int            tx_bytes;         /**< The client's request buffer.               */
    bool           held_at_open;
    kode_log_lvl_t held_min;
    bool           held_at_write;
    bool           url_at_open;      /**< The block held the URL as it opened.       */
    int            timeout_ms;       /**< The client's timeout now.                  */
    int            open_timeout_ms;  /**< It, once connected.                        */
    int            largest_write;
    uint32_t       longest_ms;       /**< The longest wait any call of a part was given. */
    uint32_t       longest_socket_ms; /**< The same, of the socket's own two.        */
    int            fetch_timeout_ms;
    int            close_snd_ms;     /**< SO_SNDTIMEO as the client closed.          */
    /* What it is told. */
    bool           init_null;
    esp_err_t      open_rc;
    uint32_t       connect_ms;       /**< What the connection takes.                 */
    int            write_max;        /**< The most one write takes; 0: all of it.    */
    uint32_t       write_ms;         /**< What each write takes.                     */
    size_t         fail_at;          /**< The wire's length a write fails at; 0: none. */
    bool           begin_fails;
    bool           end_fails;
    bool           stall;            /**< A write waits its whole timeout for nothing. */
    int64_t        fetch_rc;
    int            status;
    bool           header_stall;     /**< The open's headers wait to the end.        */
    int            fd_closed;        /**< The socket's descriptor, closed; 0: s_sv's. */
    unsigned       interims;         /**< The 1xx that come before the answer,       */
    int            interim;          /**< and their status.                          */
    uint32_t       fetch_ms;         /**< What each fetch takes.                     */
    bool           after_interim;    /**< Another byte of the peer's follows a 100.  */
    int            status_now;       /**< The status of the answer fetched last.     */
    bool           write_zero;       /**< A write answers 0 at once.                 */
    bool           unread;           /**< A byte of the peer's is there.             */
    bool           answer_on_fail;   /**< The peer's byte comes with the failure.    */
    /* The other client's, a GET's or a PUT's. */
    unsigned       other_inits;
    int            other_tx_bytes;
    size_t         other_len;
    bool           other_held;
    uint8_t        other[OTHER_LEN * 2U];
    kdrv_net_job_t other_runs;       /**< A job run while the other's open is out.   */
    bool           other_nests;
} s_f;

static uint8_t s_wire[FEED_PART_MAX * 2U];   /**< What went out on the feed. */
static size_t  s_wire_len;
static uint8_t s_want[FEED_PART_MAX * 2U];   /**< What should have.          */
static size_t  s_want_len;
static uint8_t s_body[FEED_PART_MAX];
static int     s_sv[2] = { -1, -1 };         /**< The client's end, the server's. */
static int     s_feed_tok;
static int     s_other_tok;

static esp_http_client_handle_t feed_h(void)
{
    return (esp_http_client_handle_t)&s_feed_tok;
}

/** @brief A socket option of the client's end, in milliseconds. */
static int sock_ms(int opt)
{
    struct timeval tv;
    socklen_t      n = sizeof(tv);

    (void)memset(&tv, 0, sizeof(tv));
    TEST_ASSERT_EQUAL_INT(0, getsockopt(s_sv[0], SOL_SOCKET, opt, &tv, &n));
    return (int)(((long)tv.tv_sec * 1000L) + ((long)tv.tv_usec / 1000L));
}

static bool block_holds(const char *text)
{
    size_t                     size = 0U;
    const unsigned char *const blk  = psram_stub_block(KDRV_NET_PUT_MAX, &size);
    size_t const               n    = strlen(text);
    bool                       held = false;

    for ( size_t i = 0U; (NULL != blk) && ((i + n) <= size) && (!held); ++i )
    {
        held = (memcmp(&blk[i], text, n) == 0);
    }
    return held;
}

/** @brief Whether @p n bytes of s_body, from @p from on, are anywhere in the block. */
static bool block_holds_body(size_t from, size_t n)
{
    size_t                     size = 0U;
    const unsigned char *const blk  = psram_stub_block(KDRV_NET_PUT_MAX, &size);
    bool                       held = false;

    for ( size_t i = 0U; (NULL != blk) && ((i + n) <= size) && (!held); ++i )
    {
        held = (memcmp(&blk[i], &s_body[from], n) == 0);
    }
    return held;
}

/** @brief The peer writes a byte: an answer, or a record that is none. */
static void peer_says(void);

/* ---- The client ------------------------------------------------------------ */

static kode_status_t run(kdrv_net_job_t type)
{
    kdrv_net_req_t req;

    (void)memset(&req, 0, sizeof(req));
    req.type = type;
    (void)strcpy(req.url, "https://api.example.invalid/x");
    return kdrv_net_run(&req);
}

static esp_http_client_handle_t mock_init(const esp_http_client_config_t *cfg, int n)
{
    (void)n;
    if ( strcmp(cfg->url, FEED_URL) != 0 )
    {
        s_f.other_inits++;
        s_f.other_tx_bytes = cfg->buffer_size_tx;
        return (esp_http_client_handle_t)&s_other_tok;
    }
    s_f.inits++;
    s_f.method           = (int)cfg->method;
    s_f.no_redirect      = cfg->disable_auto_redirect;
    s_f.bundle           = (NULL != cfg->crt_bundle_attach);
    s_f.first_timeout_ms = cfg->timeout_ms;
    s_f.timeout_ms       = cfg->timeout_ms;
    s_f.handler          = cfg->event_handler;
    s_f.tx_bytes         = cfg->buffer_size_tx;
    (void)strncpy(s_f.url, cfg->url, sizeof(s_f.url) - 1U);
    return s_f.init_null ? NULL : feed_h();
}

static esp_err_t mock_header(esp_http_client_handle_t h, const char *key,
                             const char *value, int n)
{
    (void)n;
    if ( feed_h() == h )
    {
        if ( strcmp(key, "Content-Type") == 0 )
        {
            (void)strncpy(s_f.type, value, sizeof(s_f.type) - 1U);
        }
        else if ( strcmp(key, "Authorization") == 0 )
        {
            (void)strncpy(s_f.auth, value, sizeof(s_f.auth) - 1U);
        }
        else
        {
            TEST_FAIL_MESSAGE(key);
        }
    }
    return ESP_OK;
}

static esp_err_t mock_timeout(esp_http_client_handle_t h, int ms, int n)
{
    (void)n;
    if ( feed_h() == h )
    {
        s_f.timeout_ms = ms;
    }
    return ESP_OK;
}

static int mock_socket(esp_http_client_handle_t h, int n)
{
    (void)n;
    TEST_ASSERT_TRUE(feed_h() == h);
    if ( 0 != s_f.fd_closed )
    {
        return s_f.fd_closed;
    }
    return s_sv[0];
}

static esp_err_t mock_open(esp_http_client_handle_t h, int len, int n)
{
    (void)n;
    if ( feed_h() != h )
    {
        if ( s_f.other_nests )
        {
            s_f.other_nests = false;
            (void)run(s_f.other_runs);
        }
        s_f.other_held = log_stub_held("HTTP_CLIENT", NULL);
        return ESP_OK;
    }
    s_f.opens++;
    s_f.open_len     = len;
    s_f.held_at_open = log_stub_held("HTTP_CLIENT", &s_f.held_min);
    s_f.url_at_open  = block_holds(FEED_URL);
    if ( ESP_OK == s_f.open_rc )
    {
        esp_http_client_event_t e;

        /* What esp_http_client_connect() does once the handshake is over. */
        time_stub_advance_ms(s_f.connect_ms);
        (void)memset(&e, 0, sizeof(e));
        e.event_id = HTTP_EVENT_ON_CONNECTED;
        e.client   = h;
        if ( NULL != s_f.handler )
        {
            TEST_ASSERT_EQUAL_INT(ESP_OK, s_f.handler(&e));
        }
        s_f.open_timeout_ms = s_f.timeout_ms;
        if ( s_f.header_stall )
        {
            time_stub_advance_ms((uint32_t)s_f.timeout_ms);
            return ESP_ERR_HTTP_WRITE_DATA;
        }
    }
    return s_f.open_rc;
}

/** @brief A wait of the feed's begins: how long the client and the socket give it. */
static void wait_seen(void)
{
    int const snd = sock_ms(SO_SNDTIMEO);
    int const rcv = sock_ms(SO_RCVTIMEO);

    TEST_ASSERT_GREATER_THAN_INT(0, s_f.timeout_ms);
    TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, snd, "no bound: the socket's send waits for ever");
    TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, rcv, "no bound: the socket's read waits for ever");
    if ( s_f.longest_ms < (uint32_t)s_f.timeout_ms )
    {
        s_f.longest_ms = (uint32_t)s_f.timeout_ms;
    }
    if ( s_f.longest_socket_ms < (uint32_t)snd )
    {
        s_f.longest_socket_ms = (uint32_t)snd;
    }
    s_f.held_at_write = s_f.held_at_write && log_stub_held("HTTP_CLIENT", NULL);
}

static void wire_put(const void *p, size_t n)
{
    TEST_ASSERT_LESS_OR_EQUAL_UINT(sizeof(s_wire), s_wire_len + n);
    (void)memcpy(&s_wire[s_wire_len], p, n);
    s_wire_len += n;
}

static void peer_says(void)
{
    TEST_ASSERT_EQUAL_INT(1, (int)send(s_sv[1], "H", 1U, 0));
    s_f.unread = true;
}

/** @brief The socket's descriptor is closed under the client. */
static void socket_lost(void)
{
    int const fd = dup(s_sv[0]);

    TEST_ASSERT_GREATER_THAN_INT(0, fd);
    (void)close(fd);
    s_f.fd_closed = fd;
}

static void peer_goes(void)
{
    (void)close(s_sv[1]);
    s_sv[1] = -1;
}

static int mock_begin(esp_http_client_handle_t h, const int len, int n)
{
    char head[16];

    (void)n;
    TEST_ASSERT_TRUE(feed_h() == h);
    wait_seen();
    s_f.begins++;
    s_f.begin_len = len;
    if ( s_f.begin_fails )
    {
        return -1;
    }
    wire_put(head, (size_t)snprintf(head, sizeof(head), "%x\r\n", (unsigned)len));
    return 0;
}

static int mock_write(esp_http_client_handle_t h, const char *buf, int len, int n)
{
    int take = len;

    (void)n;
    if ( feed_h() != h )
    {
        TEST_ASSERT_LESS_OR_EQUAL_UINT(sizeof(s_f.other), s_f.other_len + (size_t)len);
        (void)memcpy(&s_f.other[s_f.other_len], buf, (size_t)len);
        s_f.other_len += (size_t)len;
        return len;
    }
    wait_seen();
    s_f.writes++;
    if ( s_f.largest_write < len )
    {
        s_f.largest_write = len;
    }
    if ( s_f.write_zero )
    {
        return 0;
    }
    if ( s_f.stall )
    {
        time_stub_advance_ms((uint32_t)s_f.timeout_ms);
        if ( s_f.answer_on_fail )
        {
            peer_says();
        }
        return 0;
    }
    if ( (0U < s_f.fail_at) && (s_f.fail_at <= s_wire_len) )
    {
        if ( s_f.answer_on_fail )
        {
            peer_says();
        }
        return -1;
    }
    if ( (0 < s_f.write_max) && (s_f.write_max < take) )
    {
        take = s_f.write_max;
    }
    time_stub_advance_ms(s_f.write_ms);
    wire_put(buf, (size_t)take);
    return take;
}

static int mock_end(esp_http_client_handle_t h, bool last, int n)
{
    (void)n;
    TEST_ASSERT_TRUE(feed_h() == h);
    TEST_ASSERT_FALSE_MESSAGE(last, "this would write a chunk's end before the terminator");
    wait_seen();
    s_f.ends++;
    if ( s_f.end_fails )
    {
        return -1;
    }
    wire_put("\r\n", 2U);
    return 0;
}

static int64_t mock_fetch(esp_http_client_handle_t h, int n)
{
    (void)n;
    if ( feed_h() != h )
    {
        return 1;
    }
    wait_seen();
    s_f.fetches++;
    s_f.fetch_timeout_ms = s_f.timeout_ms;
    if ( s_f.unread )
    {
        char b[2];

        TEST_ASSERT_EQUAL_INT_MESSAGE(1, (int)recv(s_sv[0], b, sizeof(b), MSG_DONTWAIT),
                                      "the look took the answer's first byte");
        s_f.unread = false;
    }
    time_stub_advance_ms(s_f.fetch_ms);
    s_f.status_now = s_f.status;
    if ( 0U < s_f.interims )
    {
        s_f.interims--;
        s_f.status_now = s_f.interim;
        if ( s_f.after_interim )
        {
            peer_says();
        }
        return 0;
    }
    if ( (int64_t)(-ESP_ERR_HTTP_EAGAIN) == s_f.fetch_rc )
    {
        time_stub_advance_ms((uint32_t)s_f.timeout_ms);
    }
    return s_f.fetch_rc;
}

static int mock_status(esp_http_client_handle_t h, int n)
{
    (void)n;
    return (feed_h() == h) ? s_f.status_now : 200;
}

static int mock_read(esp_http_client_handle_t h, char *buf, int len, int n)
{
    (void)buf; (void)len; (void)n;
    TEST_ASSERT_TRUE_MESSAGE(feed_h() != h, "an answer's body was read");
    return 0;
}

static bool mock_complete(esp_http_client_handle_t h, int n)
{
    (void)h; (void)n;
    return true;
}

static bool mock_chunked(esp_http_client_handle_t h, int n)
{
    (void)h; (void)n;
    return false;
}

static esp_err_t mock_tls(esp_http_client_handle_t h, int *code, int *flags, int n)
{
    (void)h; (void)code; (void)flags; (void)n;
    return ESP_FAIL;
}

static esp_err_t mock_close(esp_http_client_handle_t h, int n)
{
    (void)n;
    if ( feed_h() == h )
    {
        s_f.closes++;
        s_f.close_snd_ms = sock_ms(SO_SNDTIMEO);
    }
    return ESP_OK;
}

static esp_err_t mock_cleanup(esp_http_client_handle_t h, int n)
{
    (void)n;
    if ( feed_h() == h )
    {
        s_f.cleanups++;
    }
    return ESP_OK;
}

/* ---- A case's beginning and end --------------------------------------------- */

static void sockets_away(void)
{
    for ( unsigned i = 0U; 2U > i; ++i )
    {
        if ( 0 <= s_sv[i] )
        {
            (void)close(s_sv[i]);
            s_sv[i] = -1;
        }
    }
}

/** @brief A mocked client, a pair of sockets, and no feed, whatever the last case left. */
static void feed_fresh(void)
{
    static const struct timeval none;

    sockets_away();
    TEST_ASSERT_EQUAL_INT(0, socketpair(AF_UNIX, SOCK_STREAM, 0, s_sv));
    (void)setsockopt(s_sv[0], SOL_SOCKET, SO_SNDTIMEO, &none, sizeof(none));
    (void)memset(&s_f, 0, sizeof(s_f));
    Mockesp_http_client_Init();
    esp_http_client_init_Stub(mock_init);
    esp_http_client_set_header_Stub(mock_header);
    esp_http_client_set_timeout_ms_Stub(mock_timeout);
    esp_http_client_get_socket_Stub(mock_socket);
    esp_http_client_open_Stub(mock_open);
    esp_http_client_chunk_write_begin_Stub(mock_begin);
    esp_http_client_write_Stub(mock_write);
    esp_http_client_chunk_write_end_Stub(mock_end);
    esp_http_client_fetch_headers_Stub(mock_fetch);
    esp_http_client_get_status_code_Stub(mock_status);
    esp_http_client_read_Stub(mock_read);
    esp_http_client_is_complete_data_received_Stub(mock_complete);
    esp_http_client_is_chunked_response_Stub(mock_chunked);
    esp_http_client_get_and_clear_last_tls_error_Stub(mock_tls);
    esp_http_client_close_Stub(mock_close);
    esp_http_client_cleanup_Stub(mock_cleanup);
    log_stub_refuse_holds(false);
    (void)run(KDRV_NET_JOB_FEED_CLOSE);
    kdrv_net_http_forget();
    (void)memset(&s_f, 0, sizeof(s_f));
    s_f.held_at_write = true;
    s_f.open_rc       = ESP_OK;
    s_f.fetch_rc      = ESP_FAIL;
    s_f.status        = -1;
    s_f.interim       = 100;
    s_wire_len        = 0U;
    s_want_len        = 0U;
    /* Bytes that repeat nowhere: a run of them found in the block is that run. */
    for ( uint32_t i = 0U, x = 1U; sizeof(s_body) > i; ++i )
    {
        x         = (x * 1664525U) + 1013904223U;
        s_body[i] = (uint8_t)(x >> 24);
    }
    time_stub_set_ms(FEED_T0_MS);
    log_stub_forget();
}

static void feed_done(void)
{
    (void)run(KDRV_NET_JOB_FEED_CLOSE);
    TEST_ASSERT_FALSE_MESSAGE(log_stub_held("HTTP_CLIENT", NULL), "the hold outlived the feed");
    Mockesp_http_client_Verify();
    Mockesp_http_client_Destroy();
    sockets_away();
}

static kode_status_t prepare(void)
{
    return kdrv_net_feed_prepare(FEED_URL, FEED_TYPE, FEED_BEARER);
}

/** @brief A feed that is open. */
static void feed_up(void)
{
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
}

static kode_status_t store(size_t len)
{
    return kdrv_net_feed_part(FEED_HEAD, sizeof(FEED_HEAD) - 1U, s_body, len,
                              FEED_TAIL, sizeof(FEED_TAIL) - 1U);
}

/** @brief Store a part of @p len body bytes and run its job. */
static kode_status_t part(size_t len)
{
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(len));
    return run(KDRV_NET_JOB_FEED_PART);
}

/** @brief The wire should have one more chunk, a part of @p len body bytes. */
static void want_part(size_t len)
{
    size_t const total = (sizeof(FEED_HEAD) - 1U) + len + (sizeof(FEED_TAIL) - 1U);

    s_want_len += (size_t)sprintf((char *)&s_want[s_want_len], "%zx\r\n%s", total, FEED_HEAD);
    (void)memcpy(&s_want[s_want_len], s_body, len);
    s_want_len += len;
    (void)memcpy(&s_want[s_want_len], FEED_TAIL "\r\n", 4U);
    s_want_len += 4U;
}

static void wire_is_wanted(void)
{
    TEST_ASSERT_EQUAL_UINT(s_want_len, s_wire_len);
    TEST_ASSERT_EQUAL_MEMORY(s_want, s_wire, s_want_len);
}

static uint16_t status_now(void)
{
    kdrv_net_http_result_t r;

    kdrv_net_http_result(&r);
    return r.status;
}

static kode_status_t other_prepare(void)
{
    return kdrv_net_http_put_prepare(OTHER_URL, s_body, OTHER_LEN, OTHER_TYPE, OTHER_BEARER);
}

/** @brief The time a job took. */
static uint32_t timed(kdrv_net_job_t type, kode_status_t *rc)
{
    uint32_t took;

    time_stub_set_ms(FEED_T0_MS);
    *rc  = run(type);
    took = khal_time_ms() - FEED_T0_MS;
    return took;
}

/* ---- The open --------------------------------------------------------------- */

TEST_CASE("an open sends a chunked POST with its type and bearer, and no redirect",
          "[kdrv_net][feed]")
{
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, s_f.inits, "the store opened a client");
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));

    TEST_ASSERT_EQUAL_UINT(1U, s_f.inits);
    TEST_ASSERT_EQUAL_UINT(1U, s_f.opens);
    TEST_ASSERT_EQUAL_INT_MESSAGE(-1, s_f.open_len, "-1 is how the client is told to chunk");
    TEST_ASSERT_EQUAL_INT((int)HTTP_METHOD_POST, s_f.method);
    TEST_ASSERT_TRUE(s_f.no_redirect);
    TEST_ASSERT_TRUE(s_f.bundle);
    TEST_ASSERT_EQUAL_INT((int)KDRV_NET_FEED_TIMEOUT_MS, s_f.first_timeout_ms);
    TEST_ASSERT_EQUAL_STRING(FEED_URL, s_f.url);
    TEST_ASSERT_EQUAL_STRING(FEED_TYPE, s_f.type);
    TEST_ASSERT_EQUAL_STRING("Bearer " FEED_BEARER, s_f.auth);
    TEST_ASSERT_TRUE_MESSAGE(s_f.url_at_open, "the search cannot see the URL at all");
    TEST_ASSERT_FALSE(block_holds(FEED_PATH));
    TEST_ASSERT_FALSE(block_holds(FEED_BEARER));
    TEST_ASSERT_FALSE_MESSAGE(block_holds(FEED_TYPE), "the type outlived the open");
    TEST_ASSERT_EQUAL_UINT(0U, s_f.fetches);
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    TEST_ASSERT_EQUAL_UINT(0U, s_f.closes);
    feed_done();
}

TEST_CASE("the longest bearer fits a feed's and a PUT's request buffer", "[kdrv_net][feed]")
{
    /* What esp_http_client puts in it: the name, ": ", the value, the CRLF, and
     * 3 bytes it keeps free. */
    size_t const auth_bytes = strlen("Authorization: \r\n") + (KDRV_NET_AUTH_MAX - 1U) + 3U;
    char         bearer[KDRV_NET_AUTH_MAX - 7U];

    (void)memset(bearer, 'b', sizeof(bearer));
    bearer[sizeof(bearer) - 1U] = '\0';

    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_feed_prepare(FEED_URL, FEED_TYPE, bearer));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_UINT(KDRV_NET_AUTH_MAX - 1U, strlen(s_f.auth));
    TEST_ASSERT_TRUE_MESSAGE((int)auth_bytes <= s_f.tx_bytes, "the feed's bearer does not fit");

    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_http_put_prepare(OTHER_URL, s_body, OTHER_LEN,
                                                             OTHER_TYPE, bearer));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_PUT));
    TEST_ASSERT_TRUE_MESSAGE((int)auth_bytes <= s_f.other_tx_bytes,
                             "the PUT's bearer does not fit");

    /* A request with no bearer of the driver's takes the client's own buffer. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_GET));
    TEST_ASSERT_EQUAL_INT(0, s_f.other_tx_bytes);
    feed_done();
}

TEST_CASE("the headers of an open wait what the connection left", "[kdrv_net][feed]")
{
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.connect_ms = 9000U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_INT((int)KDRV_NET_FEED_TIMEOUT_MS - 9000, s_f.open_timeout_ms);
    TEST_ASSERT_EQUAL_INT((int)KDRV_NET_FEED_TIMEOUT_MS - 9000, sock_ms(SO_SNDTIMEO));
    feed_done();

    /* A connection that took it all: the headers go if the socket takes them at once. */
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.connect_ms = KDRV_NET_FEED_TIMEOUT_MS + 1U;
    (void)run(KDRV_NET_JOB_FEED_OPEN);
    TEST_ASSERT_EQUAL_INT(1, s_f.open_timeout_ms);
    TEST_ASSERT_GREATER_THAN_INT_MESSAGE(0, sock_ms(SO_SNDTIMEO), "0 waits for ever");
    feed_done();
}

TEST_CASE("an open that fails leaves nothing open and lifts the hold", "[kdrv_net][feed]")
{
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.open_rc = ESP_FAIL;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_TRUE(s_f.held_at_open);
    TEST_ASSERT_FALSE(log_stub_held("HTTP_CLIENT", NULL));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.cleanups);
    TEST_ASSERT_FALSE(block_holds(FEED_PATH));
    TEST_ASSERT_FALSE(block_holds(FEED_BEARER));

    /* Nothing is open, so the close has nothing to end and the next open runs. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.cleanups);
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    s_f.open_rc = ESP_OK;
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    feed_done();

    /* A client that could not be made, and a log that could not be held quiet. */
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.init_null = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_FALSE(log_stub_held("HTTP_CLIENT", NULL));
    TEST_ASSERT_EQUAL_UINT(0U, s_f.opens);
    s_f.init_null = false;
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    log_stub_refuse_holds(true);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    log_stub_refuse_holds(false);
    TEST_ASSERT_EQUAL_UINT(1U, s_f.inits);
    TEST_ASSERT_FALSE(block_holds(FEED_PATH));
    TEST_ASSERT_FALSE(block_holds(FEED_BEARER));
    feed_done();
}

TEST_CASE("an open with nothing prepared is refused", "[kdrv_net][feed]")
{
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    feed_done();

    /* Once opened it is not there to open again. */
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.inits);
    feed_done();
}

TEST_CASE("a second open is refused while one is open", "[kdrv_net][feed]")
{
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.inits);
    TEST_ASSERT_EQUAL_UINT(0U, s_f.cleanups);
    TEST_ASSERT_FALSE(block_holds(FEED_PATH));
    TEST_ASSERT_FALSE(block_holds(FEED_BEARER));
    TEST_ASSERT_TRUE(log_stub_held("HTTP_CLIENT", NULL));

    /* The one that was open goes on. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    want_part(10U);
    wire_is_wanted();
    feed_done();
}

TEST_CASE("feed_prepare refuses what it cannot carry", "[kdrv_net][feed]")
{
    char long_url[KDRV_NET_PUT_URL_MAX + 1U];
    char long_type[KDRV_NET_PUT_TYPE_MAX + 1U];
    char long_bearer[KDRV_NET_AUTH_MAX];

    feed_fresh();
    (void)memset(long_url, 'a', sizeof(long_url));
    (void)memcpy(long_url, "https://", 8U);
    long_url[KDRV_NET_PUT_URL_MAX] = '\0';
    (void)memset(long_type, 't', sizeof(long_type));
    long_type[KDRV_NET_PUT_TYPE_MAX] = '\0';
    (void)memset(long_bearer, 'b', sizeof(long_bearer));
    long_bearer[KDRV_NET_AUTH_MAX - 7U] = '\0';

    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare(NULL, FEED_TYPE, FEED_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare(FEED_URL, NULL, FEED_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare(FEED_URL, FEED_TYPE, NULL));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare("", FEED_TYPE, FEED_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare(FEED_URL, "", FEED_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare(FEED_URL, FEED_TYPE, ""));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare("http://" FEED_HOST "/x",
                                                            FEED_TYPE, FEED_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare(long_url, FEED_TYPE, FEED_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare(FEED_URL, long_type, FEED_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_prepare(FEED_URL, FEED_TYPE, long_bearer));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_UINT(0U, s_f.inits);

    /* One character less of each is carried. */
    long_url[KDRV_NET_PUT_URL_MAX - 1U]   = '\0';
    long_type[KDRV_NET_PUT_TYPE_MAX - 1U] = '\0';
    long_bearer[KDRV_NET_AUTH_MAX - 8U]   = '\0';
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_feed_prepare(long_url, long_type, long_bearer));
    feed_done();
}

/* ---- A part ----------------------------------------------------------------- */

TEST_CASE("a part is one chunk: head, body and tail in order", "[kdrv_net][feed]")
{
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(1000U));
    TEST_ASSERT_TRUE_MESSAGE(block_holds_body(0U, 64U), "the search cannot see the part at all");
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_PART));
    want_part(1000U);
    wire_is_wanted();
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    TEST_ASSERT_EQUAL_UINT(1U, s_f.begins);
    TEST_ASSERT_EQUAL_UINT(1U, s_f.ends);
    TEST_ASSERT_EQUAL_UINT(0U, s_f.fetches);
    TEST_ASSERT_FALSE(block_holds_body(0U, 64U));
    TEST_ASSERT_FALSE(block_holds(FEED_HEAD));

    /* And the next is another. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1U));
    want_part(1U);
    wire_is_wanted();

    /* A head and a tail with nothing in them are no bytes. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_feed_part("", 0U, (const uint8_t *)"x", 1U, "", 0U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_INT(1, s_f.begin_len);
    feed_done();
}

TEST_CASE("a part is copied as it is stored", "[kdrv_net][feed]")
{
    char    head[] = "head";
    char    tail[] = "tail";
    uint8_t body[] = { 1U, 2U, 3U };

    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_feed_part(head, 4U, body, 3U, tail, 4U));
    (void)memset(head, 0, sizeof(head));
    (void)memset(tail, 0, sizeof(tail));
    (void)memset(body, 0, sizeof(body));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_UINT(16U, s_wire_len);
    TEST_ASSERT_EQUAL_MEMORY("b\r\nhead\x01\x02\x03tail\r\n", s_wire, 16U);
    feed_done();
}

TEST_CASE("a part written in pieces is written whole", "[kdrv_net][feed]")
{
    feed_up();
    s_f.write_max = 1500;   /* less than it is handed, every time */
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(20000U));
    want_part(20000U);
    wire_is_wanted();
    TEST_ASSERT_LESS_OR_EQUAL_INT_MESSAGE(2048, s_f.largest_write,
        "past half a socket's buffer the send waits again after the poll");
    TEST_ASSERT_EQUAL_UINT(1U, s_f.begins);

    /* The largest there is, whatever the socket takes. */
    s_f.write_max = 0;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(KDRV_NET_PUT_MAX));
    want_part(KDRV_NET_PUT_MAX);
    wire_is_wanted();
    feed_done();
}

TEST_CASE("a part the service answered before is not written", "[kdrv_net][feed]")
{
    feed_up();
    peer_says();
    s_f.fetch_rc = 12;
    s_f.status   = 410;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(410U, status_now());
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    TEST_ASSERT_EQUAL_UINT(0U, s_f.begins);
    TEST_ASSERT_FALSE(block_holds_body(0U, 64U));

    /* The request is over: nothing more goes into it, and it does not answer twice. */
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    TEST_ASSERT_EQUAL_UINT(1U, s_f.fetches);
    feed_done();
}

TEST_CASE("an answer with no body is an answer", "[kdrv_net][feed]")
{
    feed_up();
    peer_says();
    s_f.fetch_rc = 0;
    s_f.status   = 204;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(204U, status_now());
    feed_done();
}

TEST_CASE("a status under 100 is no 1xx: it ends the request as an answer does", "[kdrv_net][feed]")
{
    static const int under[] = { 1, 99 };

    for ( unsigned i = 0U; 2U > i; ++i )
    {
        feed_up();
        peer_says();
        s_f.fetch_rc = 0;
        s_f.status   = under[i];
        TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
        TEST_ASSERT_EQUAL_UINT16((uint16_t)under[i], status_now());
        TEST_ASSERT_EQUAL_UINT(1U, s_f.fetches);
        TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
        TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(1000U));
        feed_done();
    }
}

TEST_CASE("an answer with no status is none, and the request is over", "[kdrv_net][feed]")
{
    static const int none[] = { -1, 0 };

    for ( unsigned i = 0U; 2U > i; ++i )
    {
        feed_up();
        peer_says();
        s_f.fetch_rc = 0;
        s_f.status   = none[i];
        TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(1000U));
        TEST_ASSERT_EQUAL_UINT16(0U, status_now());
        TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
        feed_done();
    }
}

/* With TLS 1.3 the server's session ticket is a byte on the socket too. */
TEST_CASE("a byte that is no answer does not stop the part", "[kdrv_net][feed]")
{
    uint32_t t0;

    feed_up();
    peer_says();
    s_f.fetch_rc = (int64_t)(-ESP_ERR_HTTP_EAGAIN);
    t0 = khal_time_ms();
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    TEST_ASSERT_EQUAL_UINT(1U, s_f.fetches);
    TEST_ASSERT_EQUAL_INT((int)FEED_LOOK_MS, s_f.fetch_timeout_ms);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(FEED_LOOK_MS, khal_time_ms() - t0,
        "the look is short: this part still has to go out");
    want_part(1000U);
    wire_is_wanted();

    /* What came before the next part is the answer, and it is read. */
    peer_says();
    s_f.fetch_rc = 0;
    s_f.status   = 403;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(403U, status_now());
    wire_is_wanted();
    feed_done();
}

TEST_CASE("the look's wait is the socket's too", "[kdrv_net][feed]")
{
    /* A record that came by half would hold the read SO_RCVTIMEO, the connect's 15 s. */
    feed_up();
    peer_says();
    s_f.fetch_rc = 0;
    s_f.status   = 410;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    TEST_ASSERT_EQUAL_INT((int)FEED_LOOK_MS, sock_ms(SO_RCVTIMEO));
    feed_done();
}

TEST_CASE("a peer that closed is a failure, or the answer it left", "[kdrv_net][feed]")
{
    /* Nothing left: the read of its headers fails. */
    feed_up();
    peer_goes();
    s_f.fetch_rc = ESP_FAIL;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    feed_done();

    /* Nothing left, and a read that says only that nothing came. */
    feed_up();
    peer_goes();
    s_f.fetch_rc = (int64_t)(-ESP_ERR_HTTP_EAGAIN);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(1000U));
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    feed_done();

    /* A byte, and headers that fail. */
    feed_up();
    peer_says();
    s_f.fetch_rc = ESP_FAIL;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(1000U));
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    feed_done();

    /* The answer, then the end. */
    feed_up();
    peer_says();
    peer_goes();
    s_f.fetch_rc = 5;
    s_f.status   = 401;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(401U, status_now());
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    feed_done();

    /* An answer mbedTLS had read already: the socket shows the end alone. */
    feed_up();
    peer_goes();
    s_f.fetch_rc = 0;
    s_f.status   = 410;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(410U, status_now());
    feed_done();

    /* No socket at all. */
    feed_up();
    sockets_away();
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(1000U));
    TEST_ASSERT_EQUAL_UINT(0U, s_f.fetches);
    TEST_ASSERT_EQUAL_INT(0, socketpair(AF_UNIX, SOCK_STREAM, 0, s_sv));
    feed_done();
}

TEST_CASE("a socket that cannot be read is the end, or the answer already held",
          "[kdrv_net][feed]")
{
    static const struct {
        int64_t       rc;
        int           status;
        kode_status_t want;
        uint16_t      said;
    } looks[] = {
        { ESP_FAIL, -1, KODE_ERROR, 0U },
        { (int64_t)(-ESP_ERR_HTTP_EAGAIN), -1, KODE_ERROR, 0U },
        { 0, 410, KODE_OK, 410U },
    };

    for ( unsigned i = 0U; (sizeof(looks) / sizeof(looks[0])) > i; ++i )
    {
        feed_up();
        socket_lost();
        s_f.fetch_rc = looks[i].rc;
        s_f.status   = looks[i].status;
        TEST_ASSERT_EQUAL_INT(looks[i].want, part(1000U));
        TEST_ASSERT_EQUAL_UINT16(looks[i].said, status_now());
        TEST_ASSERT_EQUAL_UINT(1U, s_f.fetches);
        TEST_ASSERT_EQUAL_UINT(0U, s_f.begins);
        TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
        s_f.fd_closed = 0;
        feed_done();
    }
}

TEST_CASE("a 100 is no answer: the part is written", "[kdrv_net][feed]")
{
    static const int interims[] = { 100, 103, 199 };

    for ( unsigned i = 0U; (sizeof(interims) / sizeof(interims[0])) > i; ++i )
    {
        feed_up();
        peer_says();
        s_f.interims = 1U;
        s_f.interim  = interims[i];
        s_f.fetch_rc = ESP_FAIL;
        TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
        TEST_ASSERT_EQUAL_UINT16(0U, status_now());
        TEST_ASSERT_EQUAL_UINT(1U, s_f.fetches);
        want_part(1000U);
        wire_is_wanted();

        /* The request is alive: the next part goes too. */
        TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
        want_part(10U);
        wire_is_wanted();
        feed_done();
    }
}

TEST_CASE("a 200 is an answer", "[kdrv_net][feed]")
{
    feed_up();
    peer_says();
    s_f.fetch_rc = 0;
    s_f.status   = 200;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(200U, status_now());
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    feed_done();
}

TEST_CASE("a 100 then a 410 is a 410", "[kdrv_net][feed]")
{
    /* The 410 is there behind it: no part is written to a service that answered. */
    feed_up();
    peer_says();
    s_f.interims      = 1U;
    s_f.after_interim = true;
    s_f.fetch_rc      = 0;
    s_f.status        = 410;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(410U, status_now());
    TEST_ASSERT_EQUAL_UINT(2U, s_f.fetches);
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    feed_done();

    /* It comes before the next part. */
    feed_up();
    peer_says();
    s_f.interims = 1U;
    s_f.fetch_rc = 0;
    s_f.status   = 410;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    want_part(1000U);
    peer_says();
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(1000U));
    TEST_ASSERT_EQUAL_UINT16(410U, status_now());
    wire_is_wanted();
    feed_done();

    /* Both behind a write that fails. */
    feed_up();
    s_f.interims       = 1U;
    s_f.after_interim  = true;
    s_f.fetch_rc       = 0;
    s_f.status         = 410;
    s_f.fail_at        = 4096U;
    s_f.answer_on_fail = true;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(20000U));
    TEST_ASSERT_EQUAL_UINT16(410U, status_now());
    feed_done();

    /* A 100 alone behind a write that fails is no answer. */
    feed_up();
    s_f.interims       = 1U;
    s_f.fetch_rc       = 0;
    s_f.status         = 410;
    s_f.fail_at        = 4096U;
    s_f.answer_on_fail = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(20000U));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    feed_done();
}

TEST_CASE("a service that answers 100 without end holds a look no longer than one",
          "[kdrv_net][feed]")
{
    kode_status_t rc;

    feed_up();
    peer_says();
    s_f.interims      = 1000U;
    s_f.after_interim = true;
    s_f.fetch_ms      = 50U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(10U));
    TEST_ASSERT_EQUAL_UINT32(FEED_LOOK_MS, timed(KDRV_NET_JOB_FEED_PART, &rc));
    TEST_ASSERT_EQUAL_INT(KODE_OK, rc);
    TEST_ASSERT_EQUAL_UINT(4U, s_f.fetches);
    TEST_ASSERT_EQUAL_INT_MESSAGE(50, s_f.fetch_timeout_ms, "the last was not given what was left");
    want_part(10U);
    wire_is_wanted();
    feed_done();
}

TEST_CASE("a write that fails reads the answer that ended it", "[kdrv_net][feed]")
{
    feed_up();
    s_f.fail_at        = 4096U;
    s_f.answer_on_fail = true;
    s_f.fetch_rc       = 0;
    s_f.status         = 403;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(20000U));
    TEST_ASSERT_EQUAL_UINT16(403U, status_now());
    TEST_ASSERT_EQUAL_UINT(0U, s_f.ends);
    TEST_ASSERT_FALSE(block_holds_body(0U, 64U));
    feed_done();

    /* Nothing to read. */
    feed_up();
    s_f.fail_at = 4096U;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(20000U));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    TEST_ASSERT_EQUAL_UINT(0U, s_f.fetches);
    TEST_ASSERT_FALSE(block_holds_body(0U, 64U));
    s_f.fail_at = 0U;
    TEST_ASSERT_EQUAL_INT_MESSAGE(KODE_ERROR, part(10U), "half a chunk is out: nothing may follow");
    TEST_ASSERT_EQUAL_UINT(1U, s_f.begins);
    feed_done();

    /* A byte that was no answer. */
    feed_up();
    s_f.fail_at        = 4096U;
    s_f.answer_on_fail = true;
    s_f.fetch_rc       = (int64_t)(-ESP_ERR_HTTP_EAGAIN);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(20000U));
    feed_done();

    /* A write of nothing is a failed one: another try has nothing to wait for. */
    feed_up();
    s_f.write_zero = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(10U));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.writes);
    feed_done();

    /* The chunk's two ends fail as its bytes do. */
    feed_up();
    s_f.begin_fails = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(10U));
    TEST_ASSERT_EQUAL_UINT(0U, s_f.writes);
    feed_done();
    feed_up();
    s_f.end_fails = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(10U));
    feed_done();
}

TEST_CASE("a part resets the status an earlier request left", "[kdrv_net][feed]")
{
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_GET));
    TEST_ASSERT_EQUAL_UINT16(200U, status_now());
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());

    /* Also one that fails, and one with nothing to write. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_GET));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_GET));
    s_f.begin_fails = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(10U));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    feed_done();
}

TEST_CASE("a part past the buffer, or with none open, is refused", "[kdrv_net][feed]")
{
    static char long_head[KDRV_NET_FEED_EXTRA_MAX + 1U];

    (void)memset(long_head, 'h', sizeof(long_head));
    TEST_ASSERT_EQUAL_UINT32(96U, KDRV_NET_FEED_EXTRA_MAX);
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_part(NULL, 1U, s_body, 1U, "t", 1U));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_part("h", 1U, NULL, 1U, "t", 1U));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_part("h", 1U, s_body, 1U, NULL, 1U));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_part("h", 1U, s_body, 0U, "t", 1U));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_part(long_head, KDRV_NET_FEED_EXTRA_MAX,
                                                         s_body, KDRV_NET_PUT_MAX, "t", 1U));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_part("h", 1U, s_body, KDRV_NET_PUT_MAX,
                                                         long_head, KDRV_NET_FEED_EXTRA_MAX));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_part("h", SIZE_MAX, s_body, 2U, "t", 1U));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_part("h", 1U, s_body, SIZE_MAX, "t", 1U));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, kdrv_net_feed_part("h", 1U, s_body, 1U, "t", SIZE_MAX));
    TEST_ASSERT_EQUAL_INT_MESSAGE(KODE_ERROR, run(KDRV_NET_JOB_FEED_PART),
                                  "a part that was refused was stored");
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);

    /* Exactly what there is room for. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_feed_part(long_head, KDRV_NET_FEED_EXTRA_MAX - 1U,
                                                      s_body, KDRV_NET_PUT_MAX, "t", 1U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_INT((int)FEED_PART_MAX, s_f.begin_len);

    /* Written once: there is none for a second job. */
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.begins);
    feed_done();

    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(1000U));
    TEST_ASSERT_EQUAL_UINT(0U, s_f.begins);
    TEST_ASSERT_FALSE(block_holds_body(0U, 64U));
    feed_done();
}

/* ---- The time ---------------------------------------------------------------- */

TEST_CASE("a part past its time is a failure, each wait given what is left",
          "[kdrv_net][feed]")
{
    kode_status_t rc;
    uint32_t      took;

    feed_up();
    s_f.write_ms = 4000U;   /* every piece */
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(60000U));
    took = timed(KDRV_NET_JOB_FEED_PART, &rc);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, rc);
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    TEST_ASSERT_EQUAL_UINT(4U, s_f.writes);
    TEST_ASSERT_EQUAL_UINT32(16000U, took);   /* the fourth began with 2,800 ms left */
    TEST_ASSERT_EQUAL_INT_MESSAGE(2800, s_f.timeout_ms, "the last wait was not what was left");
    TEST_ASSERT_EQUAL_INT_MESSAGE(2800, sock_ms(SO_SNDTIMEO),
        "a write the poll let through waits the socket's own timeout");
    TEST_ASSERT_EQUAL_UINT(0U, s_f.ends);
    feed_done();
}

TEST_CASE("no part, open or close waits past KDRV_NET_FEED_TIMEOUT_MS", "[kdrv_net][feed]")
{
    kode_status_t rc;

    TEST_ASSERT_EQUAL_UINT32(15000U, KDRV_NET_FEED_TIMEOUT_MS);

    /* The open's connection, then headers the socket never takes. */
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.connect_ms   = 9000U;
    s_f.header_stall = true;
    TEST_ASSERT_EQUAL_UINT32(KDRV_NET_FEED_TIMEOUT_MS, timed(KDRV_NET_JOB_FEED_OPEN, &rc));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, rc);
    feed_done();

    feed_up();
    /* A byte that is no answer before, a socket that takes nothing, and a byte
     * that is no answer after: every wait there is, each to its end. */
    peer_says();
    s_f.fetch_rc   = (int64_t)(-ESP_ERR_HTTP_EAGAIN);
    s_f.stall      = true;
    s_f.answer_on_fail = true;
    s_f.longest_ms = 0U;
    s_f.longest_socket_ms = 0U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(60000U));
    TEST_ASSERT_EQUAL_UINT32(KDRV_NET_FEED_TIMEOUT_MS,
                             timed(KDRV_NET_JOB_FEED_PART, &rc));
    TEST_ASSERT_EQUAL_UINT(2U, s_f.fetches);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, rc);
    TEST_ASSERT_EQUAL_UINT(1U, s_f.writes);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(KDRV_NET_FEED_TIMEOUT_MS, s_f.longest_ms);
    TEST_ASSERT_LESS_OR_EQUAL_UINT32(KDRV_NET_FEED_TIMEOUT_MS, s_f.longest_socket_ms);
    feed_done();

    /* The same, with the last look made too. */
    feed_up();
    s_f.stall = true;
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(60000U));
    TEST_ASSERT_EQUAL_UINT32(KDRV_NET_FEED_TIMEOUT_MS - FEED_LOOK_MS,
                             timed(KDRV_NET_JOB_FEED_PART, &rc));
    feed_done();

    /* The close of a healthy request on a socket that takes nothing. */
    feed_up();
    s_f.stall = true;
    TEST_ASSERT_EQUAL_UINT32(FEED_END_MS, timed(KDRV_NET_JOB_FEED_CLOSE, &rc));
    TEST_ASSERT_EQUAL_INT(KODE_OK, rc);
    TEST_ASSERT_EQUAL_UINT(1U, s_f.cleanups);
    feed_done();
}

TEST_CASE("a part's time and an open's cross the wrap of the clock", "[kdrv_net][feed]")
{
    uint32_t const t0 = UINT32_MAX - 5000U;

    /* The open: 9,000 ms of connection end past the wrap. */
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.connect_ms   = 9000U;
    s_f.header_stall = true;
    time_stub_set_ms(t0);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_UINT32(t0 + KDRV_NET_FEED_TIMEOUT_MS, khal_time_ms());
    feed_done();

    /* A part: 4,000 ms a piece. */
    feed_up();
    s_f.write_ms = 4000U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(60000U));
    time_stub_set_ms(t0);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_UINT(4U, s_f.writes);
    TEST_ASSERT_EQUAL_INT(2800, s_f.timeout_ms);
    feed_done();

    /* One that fits its time, the wrap in it. */
    feed_up();
    s_f.write_ms = 1500U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(16000U));
    time_stub_set_ms(t0);
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_PART));
    want_part(16000U);
    wire_is_wanted();
    feed_done();

    /* The look, when a 100 comes with the wrap behind it. */
    feed_up();
    peer_says();
    s_f.interims      = 1000U;
    s_f.after_interim = true;
    s_f.fetch_ms      = 50U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(10U));
    time_stub_set_ms(UINT32_MAX - 99U);
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_UINT(4U, s_f.fetches);
    feed_done();
}

/* ---- The close ---------------------------------------------------------------- */

TEST_CASE("a close ends the chunks, closes and lifts the hold", "[kdrv_net][feed]")
{
    /* Healthy. */
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    want_part(10U);
    (void)memcpy(&s_want[s_want_len], "0\r\n\r\n", 5U);
    s_want_len += 5U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    wire_is_wanted();
    TEST_ASSERT_EQUAL_UINT(1U, s_f.closes);
    TEST_ASSERT_EQUAL_UINT(1U, s_f.cleanups);
    TEST_ASSERT_EQUAL_UINT(0U, s_f.fetches);
    TEST_ASSERT_EQUAL_INT_MESSAGE((int)FEED_END_MS, s_f.close_snd_ms,
        "lwIP's close() waits as long as a send when it has no memory");
    TEST_ASSERT_FALSE(log_stub_held("HTTP_CLIENT", NULL));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.cleanups);
    feed_done();

    /* With no part ever written. */
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_UINT(5U, s_wire_len);
    TEST_ASSERT_EQUAL_MEMORY("0\r\n\r\n", s_wire, 5U);
    feed_done();

    /* After a part that failed: half a chunk is out, and its end is a lie. */
    feed_up();
    s_f.fail_at = 4096U;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(20000U));
    s_f.fail_at = 0U;
    s_f.writes  = 0U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_UINT(0U, s_f.writes);
    TEST_ASSERT_EQUAL_UINT(1U, s_f.cleanups);
    TEST_ASSERT_EQUAL_INT((int)FEED_END_MS, s_f.close_snd_ms);
    TEST_ASSERT_FALSE(log_stub_held("HTTP_CLIENT", NULL));
    feed_done();

    /* After an answer. */
    feed_up();
    peer_says();
    s_f.fetch_rc = 0;
    s_f.status   = 410;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);
    TEST_ASSERT_EQUAL_UINT(1U, s_f.cleanups);
    feed_done();

    /* The end that cannot be written is no failure of the close. */
    feed_up();
    s_f.fail_at = 1U;
    s_wire_len  = 1U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.cleanups);
    feed_done();
}

TEST_CASE("a feed opens again after it closed", "[kdrv_net][feed]")
{
    feed_up();
    s_f.begin_fails = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(10U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    s_f.begin_fails = false;
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_TRUE(log_stub_held("HTTP_CLIENT", NULL));
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    want_part(10U);
    wire_is_wanted();
    feed_done();
}

TEST_CASE("a close with nothing open answers OK", "[kdrv_net][feed]")
{
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_UINT(0U, s_f.closes + s_f.cleanups + s_f.writes);
    feed_done();
}

TEST_CASE("a close forgets the URL, the bearer and the answer's body", "[kdrv_net][feed]")
{
    kdrv_net_http_result_t r;
    uint8_t                b[8];

    /* Prepared, and never opened. */
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_TRUE(block_holds(FEED_PATH));
    TEST_ASSERT_TRUE(block_holds(FEED_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_FALSE(block_holds(FEED_PATH));
    TEST_ASSERT_FALSE(block_holds(FEED_BEARER));
    TEST_ASSERT_FALSE(block_holds(FEED_TYPE));
    TEST_ASSERT_EQUAL_INT_MESSAGE(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN),
                                  "a feed that was closed was opened");
    feed_done();

    /* An answer: its body is never read, so there is none to keep. */
    feed_up();
    peer_says();
    s_f.fetch_rc = 12;
    s_f.status   = 403;
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    kdrv_net_http_result(&r);
    TEST_ASSERT_EQUAL_UINT32(0U, r.kept);
    TEST_ASSERT_EQUAL_UINT32(0U, r.body_len);
    TEST_ASSERT_EQUAL_UINT32(0U, kdrv_net_http_body(0U, b, sizeof(b)));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_UINT32(0U, kdrv_net_http_body(0U, b, sizeof(b)));
    feed_done();
}

TEST_CASE("a close wipes a stored part that was never sent", "[kdrv_net][feed]")
{
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(1000U));
    TEST_ASSERT_TRUE(block_holds_body(900U, 64U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_FALSE(block_holds_body(0U, 64U));
    TEST_ASSERT_FALSE(block_holds_body(900U, 64U));
    TEST_ASSERT_EQUAL_UINT_MESSAGE(5U, s_wire_len, "the part went out with the end");

    /* Nor does the next feed find it. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_PART));
    feed_done();
}

/* ---- The log ------------------------------------------------------------------ */

TEST_CASE("the client's log is held from the open to the close", "[kdrv_net][feed]")
{
    static const kdrv_net_header_t auth[] = { { "Authorization", "Bearer x" }, { NULL, NULL } };
    kdrv_net_http_result_t         r;

    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_FALSE(log_stub_held("HTTP_CLIENT", NULL));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_TRUE(s_f.held_at_open);
    TEST_ASSERT_TRUE(KODE_LOG_INFO <= s_f.held_min);
    TEST_ASSERT_TRUE(log_stub_held("HTTP_CLIENT", NULL));

    /* A GET and a PUT take the hold and give it back; the feed's stays. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_http_get("https://api.example.invalid/x", auth, NULL,
                                                     0U, &r, 1000U));
    TEST_ASSERT_TRUE(s_f.other_held);
    TEST_ASSERT_TRUE_MESSAGE(log_stub_held("HTTP_CLIENT", NULL), "the GET lifted the feed's hold");
    TEST_ASSERT_EQUAL_INT(KODE_OK, other_prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_PUT));
    TEST_ASSERT_TRUE_MESSAGE(log_stub_held("HTTP_CLIENT", NULL), "the PUT lifted the feed's hold");

    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    TEST_ASSERT_TRUE(s_f.held_at_write);
    s_f.begin_fails = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(10U));
    TEST_ASSERT_TRUE_MESSAGE(log_stub_held("HTTP_CLIENT", NULL), "a failed part lifted the hold");
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_FALSE(log_stub_held("HTTP_CLIENT", NULL));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));

    /* A close while an app's GET is out: the GET's hold is the GET's to lift, and
     * a close with nothing open gives back none. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.begin_fails = false;
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    for ( unsigned i = 0U; 2U > i; ++i )
    {
        s_f.other_nests = true;
        s_f.other_runs  = KDRV_NET_JOB_FEED_CLOSE;
        s_f.other_held  = false;
        TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_http_get("https://api.example.invalid/x", auth,
                                                         NULL, 0U, &r, 1000U));
        TEST_ASSERT_TRUE(s_f.other_held);
        TEST_ASSERT_FALSE(log_stub_held("HTTP_CLIENT", NULL));
    }

    /* An open while it is out: the GET's end leaves the feed's. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.other_nests = true;
    s_f.other_runs  = KDRV_NET_JOB_FEED_OPEN;
    TEST_ASSERT_EQUAL_INT(KODE_OK, kdrv_net_http_get("https://api.example.invalid/x", auth, NULL,
                                                     0U, &r, 1000U));
    TEST_ASSERT_TRUE(log_stub_held("HTTP_CLIENT", NULL));

    /* An open refused because one is open takes no hold of its own. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_FALSE(log_stub_held("HTTP_CLIENT", NULL));
    feed_done();
}

/** @brief No line kept names more of the feed than its host. */
static void lines_are_clean(void)
{
    TEST_ASSERT_FALSE(log_stub_saw("S3cretToken"));
    TEST_ASSERT_FALSE(log_stub_saw("/kodes/"));
    TEST_ASSERT_FALSE(log_stub_saw(FEED_BEARER));
    log_stub_forget();
}

TEST_CASE("no line of a feed names more than its host", "[kdrv_net][feed]")
{
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.open_rc = ESP_ERR_HTTP_CONNECT;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_TRUE_MESSAGE(log_stub_saw("POST " FEED_HOST ": "), "a failed open says nothing");
    lines_are_clean();

    s_f.open_rc = ESP_OK;
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    lines_are_clean();
    s_f.begin_fails = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(10U));
    TEST_ASSERT_TRUE_MESSAGE(log_stub_saw("feed"), "a failed part says nothing");
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, part(10U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    lines_are_clean();

    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    log_stub_refuse_holds(true);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    log_stub_refuse_holds(false);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    s_f.init_null = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    lines_are_clean();
    feed_done();
}

/* ---- One buffer for a PUT and a part ------------------------------------------- */

TEST_CASE("a picture prepared over a part: the picture goes, the part is an error",
          "[kdrv_net][feed]")
{
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(1000U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, other_prepare());
    TEST_ASSERT_FALSE_MESSAGE(block_holds_body(900U, 64U), "the part's end was left behind");
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_PUT));
    TEST_ASSERT_EQUAL_UINT16(200U, status_now());
    TEST_ASSERT_EQUAL_UINT(OTHER_LEN, s_f.other_len);
    TEST_ASSERT_EQUAL_MEMORY(s_body, s_f.other, OTHER_LEN);
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_UINT16(0U, status_now());
    TEST_ASSERT_EQUAL_UINT(0U, s_wire_len);

    /* The other order: the part's job finds the picture, and leaves it. */
    s_f.other_len = 0U;
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(1000U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, other_prepare());
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, s_wire_len, "a picture went out on the mirror");
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_PUT));
    TEST_ASSERT_EQUAL_UINT(OTHER_LEN, s_f.other_len);

    /* No byte of it was lost: the request is as healthy as it was. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, part(10U));
    want_part(10U);
    wire_is_wanted();
    feed_done();
}

TEST_CASE("a part stored over a picture: the part goes, the picture is an error",
          "[kdrv_net][feed]")
{
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, other_prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(100U));
    TEST_ASSERT_FALSE(block_holds(OTHER_BEARER));
    TEST_ASSERT_FALSE(block_holds(OTHER_URL));
    TEST_ASSERT_FALSE_MESSAGE(block_holds_body(200U, 64U), "the picture's end was left behind");
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_HTTP_PUT));
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0U, s_f.other_inits, "a part went out as a picture");
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_PART));
    want_part(100U);
    wire_is_wanted();

    /* The other order. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, other_prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(100U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_PART));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_HTTP_PUT));
    TEST_ASSERT_EQUAL_UINT(0U, s_f.other_inits);
    feed_done();
}

TEST_CASE("a feed and a picture prepared one over the other: the last is the one",
          "[kdrv_net][feed]")
{
    feed_fresh();
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, other_prepare());
    TEST_ASSERT_FALSE(block_holds(FEED_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_UINT(0U, s_f.inits + s_f.other_inits);
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_PUT));
    TEST_ASSERT_EQUAL_UINT(OTHER_LEN, s_f.other_len);

    TEST_ASSERT_EQUAL_INT(KODE_OK, other_prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    TEST_ASSERT_FALSE(block_holds_body(0U, 64U));
    TEST_ASSERT_FALSE(block_holds(OTHER_BEARER));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, run(KDRV_NET_JOB_HTTP_PUT));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.other_inits);
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_UINT(1U, s_f.opens);
    feed_done();
}

TEST_CASE("a close leaves a picture prepared, and a forget leaves the feed's",
          "[kdrv_net][feed]")
{
    feed_up();
    TEST_ASSERT_EQUAL_INT(KODE_OK, other_prepare());
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_CLOSE));
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_HTTP_PUT));
    TEST_ASSERT_EQUAL_UINT(OTHER_LEN, s_f.other_len);

    TEST_ASSERT_EQUAL_INT(KODE_OK, prepare());
    kdrv_net_http_forget();
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_OPEN));
    TEST_ASSERT_EQUAL_INT(KODE_OK, store(10U));
    kdrv_net_http_forget();
    TEST_ASSERT_EQUAL_INT(KODE_OK, run(KDRV_NET_JOB_FEED_PART));
    want_part(10U);
    (void)memmove(s_wire, &s_wire[5], s_wire_len - 5U);   /* past the first feed's end */
    s_wire_len -= 5U;
    wire_is_wanted();
    feed_done();
}
