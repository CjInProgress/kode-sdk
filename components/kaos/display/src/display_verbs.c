/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file display_verbs.c
 * @brief AO_Display's console verbs: `display_info` and `mirror_*`, registered by kaos_display_start().
 */
#include <inttypes.h>

#include "sdkconfig.h"

#include "kaos.h"
#include "kdrv_display.h"

#include "console_verbs.h"
#include "kverbs.h"

/**
 * @brief display_info: the DSI link's counters since the panel came up.
 *
 * Synchronous: the counters are statics the frame interrupt writes, and reading
 * them touches no device. An underrun shows only on the glass, never in a capture.
 */
static void h_display_info(const kverb_t *c, const karg_val_t *v)
{
    kdrv_display_link_t link;

    (void)c; (void)v;
    kdrv_display_link(&link);
    console_reply(">|display frames=%" PRIu32 " underruns=%" PRIu32 " dpi=%" PRIu32 " ack=%" PRIu32 " phy=%" PRIu32 " "
          "other=%" PRIu32 " st0=0x%08" PRIx32 " st1=0x%08" PRIx32 " missed=%" PRIu32,
          (uint32_t)link.frames, (uint32_t)link.underruns,
          (uint32_t)link.dpi, (uint32_t)link.ack,
          (uint32_t)link.phy, (uint32_t)link.other,
          (uint32_t)link.st0, (uint32_t)link.st1,
          (uint32_t)link.missed);
    console_reply(">ok");
}

#if CONFIG_KODEOS_MIRROR
/* ---- The mirror ------------------------------------------------------------
 * AO_Display owns the codec, the scaler and the credit window, so these verbs
 * only post events: the console's start, the stop and the ack answer at once.
 * mirror_info waits for AO_Display's status reply.
 *
 * `mirror_start dst=http` is AO_Net's: it streams the glass over the Kode
 * channel's session and answers what it took. mirror_stop ends both mirrors
 * and mirror_info tells of both. A verb AO_Net has no room for answers busy.
 */

#if CONFIG_KODEOS_MIRROR_HTTP
/* AO_Net, named weakly (KAOS_WEAK, kaos.h): naming it strongly would bring the
 * network into every app that shows something. */
KAOS_WEAK void kaos_net_start(void);
KAOS_WEAK bool net_mirror_request(QActive *who, const char *token, uint8_t scale,
                                  uint8_t quality, uint16_t secs);
KAOS_WEAK bool net_mirror_stop(uint8_t why);
KAOS_WEAK bool net_mirror_info_request(QActive *who);

#define DISPLAY_V_TENTHS  10U  /**< Tenths in one, for `fps=`. */
#endif

/* The pair the JPEG measurements found usable on the air (9.4 KB a frame at
 * 205x251): the console's defaults, not just the state machine's fallback.
 * The quality is HTTP's too, and bare, so `help` prints it. */
#define DISPLAY_V_MIRROR_SCALE_DEF  2U  /**< The console's `scale=` when absent. */
#define DISPLAY_V_MIRROR_Q_DEF_N    70  /**< `q=` when absent. */

/* The slots of A_MIRROR, in the order it declares its keys. */
#define MIRROR_ARG_SCALE  0U  /**< `scale`. */
#define MIRROR_ARG_Q      1U  /**< `q`. */
#define MIRROR_ARG_DST    2U  /**< `dst`. */
#define MIRROR_ARG_TOKEN  3U  /**< `token`. */
#define MIRROR_ARG_SECS   4U  /**< `secs`. */
#define MIRROR_DST_HTTP   1U  /**< `dst=http`, as EN_MIRROR_DST orders them. */

/** @brief Whose answer the verb that holds the console waits for. */
typedef enum {
    MIRROR_WAIT_NONE = 0,  /**< Nobody's. */
    MIRROR_WAIT_DISPLAY,   /**< mirror_info: AO_Display's DISPLAY_MIRROR_INFO_SIG. */
    MIRROR_WAIT_NET,       /**< mirror_info: AO_Net's NET_MIRROR_INFO_SIG. */
    MIRROR_WAIT_START      /**< mirror_start: AO_Net's NET_MIRROR_RSP_SIG. */
} mirror_wait_t;

static mirror_wait_t s_mirror_wait;

/** @brief `>ok`, or busy when AO_Net had no room for what the verb asked. */
static void mirror_reply(bool taken)
{
    if ( taken )
    {
        console_reply(">ok");
    }
    else
    {
        console_reply_err(KCLI_ERR_BUSY, "busy");
    }
}

/** @brief Close the verb that holds the console. */
static void mirror_verb_end(void)
{
    console_end();
    s_mirror_wait = MIRROR_WAIT_NONE;
}

/** @brief The order's `q`, or what an absent one means. */
static uint8_t mirror_quality(const karg_val_t *v)
{
    uint8_t quality = (uint8_t)DISPLAY_V_MIRROR_Q_DEF_N;

    if ( v[MIRROR_ARG_Q].present )
    {
        quality = (uint8_t)v[MIRROR_ARG_Q].u;
    }
    return quality;
}

/** @brief The order's `scale`, or @p def, which each destination has its own of. */
static uint8_t mirror_scale(const karg_val_t *v, uint8_t def)
{
    uint8_t scale = def;

    if ( v[MIRROR_ARG_SCALE].present )
    {
        scale = (uint8_t)v[MIRROR_ARG_SCALE].u;
    }
    return scale;
}

#if CONFIG_KODEOS_MIRROR_HTTP
/**
 * @brief mirror_start dst=http: check the order and hand it to AO_Net, whose
 *        NET_MIRROR_RSP_SIG closes the verb.
 *
 * Open to every source: the frames do not come down this wire.
 */
static void mirror_http_start(const kverb_t *c, const karg_val_t *v)
{
    if ( !v[MIRROR_ARG_TOKEN].present )
    {
        console_reply_err(KCLI_ERR_MISSING, "token");
    }
    else if ( !kshot_token_valid(v[MIRROR_ARG_TOKEN].s) )
    {
        console_reply_err(KCLI_ERR_VALUE, "token");
    }
    else if ( !console_owner_absent(&kaos_net_start) )
    {
        uint8_t  quality = mirror_quality(v);
        uint16_t secs    = (uint16_t)KMIRROR_HTTP_SECS_DEFAULT;

        if ( KMIRROR_QUALITY_MAX < quality )
        {
            quality = (uint8_t)KMIRROR_QUALITY_MAX;
        }
        if ( v[MIRROR_ARG_SECS].present )
        {
            secs = (uint16_t)v[MIRROR_ARG_SECS].u;
        }
        if ( net_mirror_request(AO_Console, v[MIRROR_ARG_TOKEN].s,
                                mirror_scale(v, (uint8_t)KMIRROR_HTTP_SCALE_DEFAULT),
                                quality, secs) )
        {
            console_begin(c->verb);
            s_mirror_wait = MIRROR_WAIT_START;
        }
        else
        {
            mirror_reply(false);
        }
    }
    else
    {
        /* Refused: AO_Net is not in the image. */
    }
}
#endif

/**
 * @brief End the mirror over HTTP, if this image can have one.
 * @param why The reason.
 * @return false when AO_Net had no room for the stop.
 */
static bool mirror_http_stop(kmirror_why_t why)
{
    bool taken = true;

#if CONFIG_KODEOS_MIRROR_HTTP
    if ( kaos_linked(&kaos_net_start) )
    {
        taken = net_mirror_stop((uint8_t)why);
    }
#else
    (void)why;
#endif
    return taken;
}

/**
 * @brief mirror_start to the console: begin streaming the panel, once the
 *        mirror over HTTP has been told to end. Refused from the Kode channel:
 *        its frames are `>|m=` records.
 */
static void mirror_console_start(const karg_val_t *v)
{
    if ( v[MIRROR_ARG_TOKEN].present )
    {
        console_reply_err(KCLI_ERR_VALUE, "token");
    }
    else if ( v[MIRROR_ARG_SECS].present )
    {
        console_reply_err(KCLI_ERR_VALUE, "secs");
    }
    else if ( console_src_allows(CONSOLE_NEED_WIRE) )
    {
        bool const taken = mirror_http_stop(KMIRROR_W_REPLACED);

        if ( taken )
        {
            display_mirror_start(mirror_scale(v, (uint8_t)DISPLAY_V_MIRROR_SCALE_DEF),
                                 mirror_quality(v));
        }
        mirror_reply(taken);
    }
    else
    {
        /* Refused: the port carries no frames. */
    }
}

/** @brief mirror_start: stream the panel to `dst`, the console when absent. */
static void h_mirror_start(const kverb_t *c, const karg_val_t *v)
{
#if CONFIG_KODEOS_MIRROR_HTTP
    if ( v[MIRROR_ARG_DST].present && (MIRROR_DST_HTTP == v[MIRROR_ARG_DST].u) )
    {
        mirror_http_start(c, v);
    }
    else
    {
        mirror_console_start(v);
    }
#else
    (void)c;
    mirror_console_start(v);
#endif
}

/** @brief mirror_stop: stop streaming; a mirror nobody acks stalls anyway. */
static void h_mirror_stop(const kverb_t *c, const karg_val_t *v)
{
    (void)c; (void)v;
    display_mirror_stop();
    mirror_reply(mirror_http_stop(KMIRROR_W_STOPPED));
}

/**
 * @brief mirror_ack seq=<n>: the host has received up to @c seq. Required:
 *        display_mirror_ack() will not open the credit window without it.
 */
static void h_mirror_ack(const kverb_t *c, const karg_val_t *v)
{
    (void)c;
    display_mirror_ack((uint16_t)v[0].u);
    console_reply(">ok");
}

/** @brief mirror_info: AO_Display answers first, then AO_Net. */
static void h_mirror_info(const kverb_t *c, const karg_val_t *v)
{
    (void)v;
    console_begin(c->verb);
    s_mirror_wait = MIRROR_WAIT_DISPLAY;
    display_mirror_info_request();
}

/** @brief AO_Display's answer to mirror_info: its record, then AO_Net is asked or the verb ends. */
static void mirror_console_info(MirrorInfoEvt const *m)
{
    console_reply(">|mirror=%s paused=%s scale=%" PRIu32 " q=%" PRIu32
                  " window=%" PRIu32 " in_flight=%" PRIu32 " sent=%" PRIu32
                  " stalls=%" PRIu32,
                  console_on_off(m->on), console_on_off(m->paused),
                  (uint32_t)m->scale, (uint32_t)m->quality,
                  (uint32_t)m->window, (uint32_t)m->in_flight,
                  (uint32_t)m->sent, (uint32_t)m->stalls);
#if CONFIG_KODEOS_MIRROR_HTTP
    if ( !kaos_linked(&kaos_net_start) )
    {
        mirror_reply(true);
        mirror_verb_end();
    }
    else if ( net_mirror_info_request(AO_Console) )
    {
        s_mirror_wait = MIRROR_WAIT_NET;
    }
    else
    {
        mirror_reply(false);
        mirror_verb_end();
    }
#else
    mirror_reply(true);
    mirror_verb_end();
#endif
}

#if CONFIG_KODEOS_MIRROR_HTTP
/** @brief AO_Net's answer to mirror_info. */
static void mirror_http_info(NetMirrorInfoEvt const *m)
{
    static const char *const STATES[] = {
        "idle", "opening", "running"  /* kmirror_state_t's order. */
    };

    console_reply(">|mirror dst=http state=%s frames=%" PRIu32 " bytes=%" PRIu32
                  " fps=%" PRIu32 ".%" PRIu32 " left_s=%" PRIu32 " why=%s",
                  console_word(STATES, sizeof(STATES) / sizeof(STATES[0]), m->state),
                  (uint32_t)m->frames, (uint32_t)m->bytes,
                  (uint32_t)m->fps_x10 / DISPLAY_V_TENTHS,
                  (uint32_t)m->fps_x10 % DISPLAY_V_TENTHS,
                  (uint32_t)m->left_s, kmirror_why_word(m->why));
    console_reply(">ok");
    mirror_verb_end();
}

/** @brief AO_Net's answer to mirror_start. */
static void mirror_http_started(NetMirrorRspEvt const *r)
{
    switch ( r->result )
    {
        case (uint8_t)KMIRROR_R_OK:
            console_reply(">|mirror dst=http scale=%" PRIu32 " q=%" PRIu32 " secs=%" PRIu32,
                          (uint32_t)r->scale, (uint32_t)r->quality, (uint32_t)r->secs);
            console_reply(">ok");
            break;
        case (uint8_t)KMIRROR_R_CHANNEL:
            console_reply_err(KCLI_ERR_REJECT, "channel");
            break;
        case (uint8_t)KMIRROR_R_BUSY:
        default:
            mirror_reply(false);
            break;
    }
    mirror_verb_end();
}
#endif

/** @brief The answers to mirror_info and to mirror_start over HTTP. */
static bool display_answer(QEvt const *e)
{
    bool handled = false;

    if ( ((QSignal)DISPLAY_MIRROR_INFO_SIG == e->sig) && (MIRROR_WAIT_DISPLAY == s_mirror_wait) )
    {
        mirror_console_info(Q_EVT_CAST(MirrorInfoEvt));
        handled = true;
    }
#if CONFIG_KODEOS_MIRROR_HTTP
    else if ( ((QSignal)NET_MIRROR_INFO_SIG == e->sig) && (MIRROR_WAIT_NET == s_mirror_wait) )
    {
        mirror_http_info(Q_EVT_CAST(NetMirrorInfoEvt));
        handled = true;
    }
    else if ( ((QSignal)NET_MIRROR_RSP_SIG == e->sig) && (MIRROR_WAIT_START == s_mirror_wait) )
    {
        mirror_http_started(Q_EVT_CAST(NetMirrorRspEvt));
        handled = true;
    }
#endif
    else
    {
        /* Nobody waits for it. */
    }
    return handled;
}

static const char *const EN_MIRROR_DST[] = {
    "console",
#if CONFIG_KODEOS_MIRROR_HTTP
    "http",
#endif
};

/* The bounds of `scale` and `q` are display_mirror_start()'s: it rewrites any
 * scale but 1 or 2 to 1 and a quality outside 1..100 to 70. `scale` and `secs`
 * print no default: each destination has its own scale, and `secs` is HTTP's
 * alone. `token` and `secs` are keys in every build: one without HTTP refuses
 * them as the console does. */
static const karg_spec_t A_MIRROR[] = {
    { .key = "scale", .required = false, .type = KARG_UINT,
      .min = 1U, .max = 2U },
    { .key = "q", .required = false, .type = KARG_UINT,
      .min = 1U, .max = 100U, .def = CONSOLE_STRINGIFY(DISPLAY_V_MIRROR_Q_DEF_N) },
    { .key = "dst", .required = false, .type = KARG_ENUM,
      .enums = EN_MIRROR_DST,
      .n_enums = (uint8_t)(sizeof(EN_MIRROR_DST) / sizeof(EN_MIRROR_DST[0])),
      .def = "console" },
    { .key = "token", .required = false, .type = KARG_STRING },
    { .key = "secs", .required = false, .type = KARG_UINT,
      .min = 1U, .max = KMIRROR_HTTP_SECS_MAX },
};
static const karg_spec_t A_MIRROR_ACK[] = {
    { .key = "seq", .required = true, .type = KARG_UINT,
      .min = 0U, .max = UINT16_MAX },
};
#endif /* CONFIG_KODEOS_MIRROR */

static const kverb_t DISPLAY_VERBS[] = {
#if CONFIG_KODEOS_MIRROR
    { "mirror_start", A_MIRROR,     KVERB_KEYS(A_MIRROR),     h_mirror_start },
    { "mirror_stop",  NULL,         0U,                       h_mirror_stop  },
    { "mirror_ack",   A_MIRROR_ACK, KVERB_KEYS(A_MIRROR_ACK), h_mirror_ack   },
    { "mirror_info",  NULL,         0U,                       h_mirror_info  },
#endif
    { "display_info", NULL,         0U,                       h_display_info },
};

const kverbs_t display_verbs = {
    .verbs = DISPLAY_VERBS, .n = sizeof(DISPLAY_VERBS) / sizeof(DISPLAY_VERBS[0]),
#if CONFIG_KODEOS_MIRROR
    .answer = display_answer,
#endif
};
