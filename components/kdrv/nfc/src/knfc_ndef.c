/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file knfc_ndef.c
 * @brief The NDEF record codec.
 */
#include "knfc_ndef.h"

#include <string.h>

/*
 * The header of a single, well-known record:
 *   MB 1  it is the first record
 *   ME 1  and the last
 *   CF 0  not chunked
 *   SR    the payload length fits one byte, or takes four
 *   IL 0  no ID field
 *   TNF 1 NFC Forum well-known type
 */
#define HDR_WKT        0xC1U
#define TYPE_URI       'U'
#define TYPE_TEXT      'T'
#define TYPE_LEN       1U      /**< Bytes of either type.                */

#define HDR_CF_BIT     0x20U   /**< A chunk: the payload goes on.        */
#define HDR_SR_BIT     0x10U   /**< Short record.                        */
#define HDR_IL_BIT     0x08U   /**< An ID field follows the type.        */
#define HDR_TNF_MASK   0x07U   /**< What the type is.                    */

#define TLV_NULL       0x00U
#define TLV_LONG_LEN   0xFFU   /**< The length is the next two bytes.    */
#define TLV_HDR        2U      /**< The tag and a one-byte length.       */
#define TLV_HDR_LONG   4U      /**< The tag and a three-byte length.     */

#define SHORT_MAX      255U    /**< The largest payload a short record has. */
#define SHORT_HDR      3U      /**< Its bytes before the type.           */
#define LONG_HDR       6U      /**< A long record's.                     */
#define LEN_BYTES      4U      /**< Bytes of a long record's length.     */
#define TLV_SHORT_MAX  254U    /**< The largest message a one-byte TLV has. */
#define TLV_LONG_MAX   65534U  /**< And a three-byte one.                */
#define LANG_MAX       63U     /**< Six bits of the status byte.         */
#define TEXT_UTF16     0x80U   /**< Status byte bit 7.                   */
#define TEXT_LANG_MASK 0x3FU
#define BYTE_BITS      8U
#define BYTE_MASK      0xFFU

/** @brief The prefixes worth spending a code on, longest first. */
static const struct {
    uint8_t     code;
    const char *txt;
} WRITE_PREFIXES[] = {
    { 0x02U, "https://www." },
    { 0x01U, "http://www."  },
    { 0x04U, "https://"     },
    { 0x03U, "http://"      },
    { 0x06U, "mailto:"      },
    { 0x05U, "tel:"         },
};

/*
 * The NFC Forum's whole table. Writing uses the six above; reading needs all
 * of them, because the tag in your hand may have been written by anything.
 * An unknown code is not an error - the URI simply comes back without a
 * prefix, which is closer to the truth than refusing to read it.
 */
static const char *const READ_PREFIXES[] = {
    "",                    "http://www.",  "https://www.",
    "http://",             "https://",     "tel:",
    "mailto:",             "ftp://anonymous:anonymous@",
    "ftp://ftp.",          "ftps://",      "sftp://",
    "smb://",              "nfs://",       "ftp://",
    "dav://",              "news:",        "telnet://",
    "imap:",               "rtsp://",      "urn:",
    "pop:",                "sip:",         "sips:",
    "tftp:",               "btspp://",     "btl2cap://",
    "btgoep://",           "tcpobex://",   "irdaobex://",
    "file://",             "urn:epc:id:",  "urn:epc:tag:",
    "urn:epc:pat:",        "urn:epc:raw:", "urn:epc:",
    "urn:nfc:",
};

/**
 * @brief Case-insensitive comparison of @p n bytes, ASCII only.
 *
 * Written out rather than taken from strings.h: strncasecmp is a POSIX
 * function and this file is compiled for the board as well as for the host.
 *
 * @param a First string.
 * @param b Second string.
 * @param n How many bytes to compare.
 * @return true when they match.
 */
static bool same_ci(const char *a, const char *b, size_t n)
{
    for ( size_t i = 0U; i < n; ++i )
    {
        char ca = a[i];
        char cb = b[i];
        if ( ('A' <= ca) && ('Z' >= ca) )
        {
            ca = (char)(ca + ('a' - 'A'));
        }
        if ( ('A' <= cb) && ('Z' >= cb) )
        {
            cb = (char)(cb + ('a' - 'A'));
        }
        if ( ca != cb )
        {
            return false;
        }
        if ( '\0' == ca )
        {
            return true;
        }
    }
    return true;
}

/**
 * @brief Split @p uri into a prefix code and the rest of it.
 *
 * @param uri  The link.
 * @param rest Out: what follows the prefix. Never NULL on return.
 * @return The prefix code, 0 when none matched.
 */
static uint8_t uri_split(const char *uri, const char **rest)
{
    for ( size_t i = 0U;
         (sizeof(WRITE_PREFIXES) / sizeof(WRITE_PREFIXES[0])) > i; ++i )
    {
        size_t n = strlen(WRITE_PREFIXES[i].txt);
        if ( same_ci(uri, WRITE_PREFIXES[i].txt, n) )
        {
            *rest = uri + n;
            return WRITE_PREFIXES[i].code;
        }
    }
    *rest = uri;
    return 0U;
}

/**
 * @brief Write a single well-known record's header, short or long by its
 *        payload.
 *
 * @param type    The record's one-letter type.
 * @param pay_len Bytes of payload that follow.
 * @param out     Out: the header.
 * @param cap     How many bytes @p out holds, for the header and the payload.
 * @return How many bytes were written; 0 when the record does not fit.
 */
static size_t record_open(uint8_t type, size_t pay_len, uint8_t *out, size_t cap)
{
    const bool is_short = SHORT_MAX >= pay_len;
    size_t     head     = LONG_HDR + TYPE_LEN;
    size_t     k        = 0U;

    if ( is_short )
    {
        head = SHORT_HDR + TYPE_LEN;
    }
    if ( (head + pay_len) > cap )
    {
        return 0U;
    }
    out[0] = (uint8_t)HDR_WKT;
    out[1] = (uint8_t)TYPE_LEN;
    k      = 2U;
    if ( is_short )
    {
        out[0] |= (uint8_t)HDR_SR_BIT;
        out[k]  = (uint8_t)pay_len;
        ++k;
    }
    else
    {
        for ( size_t i = 0U; LEN_BYTES > i; ++i )
        {
            out[k] = (uint8_t)((pay_len >> (BYTE_BITS * (LEN_BYTES - 1U - i))) & BYTE_MASK);
            ++k;
        }
    }
    out[k] = type;
    ++k;
    return k;
}

kode_status_t knfc_ndef_make_uri(const char *uri, uint8_t *out, size_t cap,
                                 size_t *used)
{
    if ( (NULL == uri) || (NULL == out) || (NULL == used) )
    {
        return KODE_DENIED;
    }

    const char *rest = NULL;
    uint8_t     code = uri_split(uri, &rest);
    size_t      len  = strlen(rest);
    size_t      k    = record_open((uint8_t)TYPE_URI, 1U + len, out, cap);

    if ( 0U == k )
    {
        return KODE_NO_RESOURCES;
    }
    out[k] = code;
    ++k;
    if ( 0U < len )
    {
        (void)memcpy(&out[k], rest, len);
    }
    *used = k + len;
    return KODE_OK;
}

kode_status_t knfc_ndef_make_text(const char *text, const char *lang,
                                  uint8_t *out, size_t cap, size_t *used)
{
    if ( (NULL == text) || (NULL == out) || (NULL == used) )
    {
        return KODE_DENIED;
    }
    if ( (NULL == lang) || ('\0' == lang[0]) )
    {
        lang = "en";
    }

    size_t lang_len = strlen(lang);
    size_t txt_len  = strlen(text);
    if ( LANG_MAX < lang_len )
    {
        return KODE_DENIED;
    }

    size_t k = record_open((uint8_t)TYPE_TEXT, 1U + lang_len + txt_len, out, cap);

    if ( 0U == k )
    {
        return KODE_NO_RESOURCES;
    }
    /* Bit 7 clear is UTF-8; the low six bits are the language's length. */
    out[k] = (uint8_t)(lang_len & TEXT_LANG_MASK);
    ++k;
    (void)memcpy(&out[k], lang, lang_len);
    k += lang_len;
    if ( 0U < txt_len )
    {
        (void)memcpy(&out[k], text, txt_len);
        k += txt_len;
    }
    *used = k;
    return KODE_OK;
}

kode_status_t knfc_ndef_wrap_tlv(const uint8_t *msg, size_t msg_len,
                                 uint8_t *out, size_t cap, size_t *used)
{
    size_t head = TLV_HDR;

    if ( (NULL == msg) || (NULL == out) || (NULL == used) )
    {
        return KODE_DENIED;
    }
    if ( TLV_SHORT_MAX < msg_len )
    {
        head = TLV_HDR_LONG;
    }
    if ( (TLV_LONG_MAX < msg_len) || ((head + msg_len + 1U) > cap) )
    {
        return KODE_NO_RESOURCES;
    }

    out[0] = (uint8_t)KNFC_TLV_NDEF;
    if ( TLV_HDR == head )
    {
        out[1] = (uint8_t)msg_len;
    }
    else
    {
        out[1] = (uint8_t)TLV_LONG_LEN;
        out[2] = (uint8_t)(msg_len >> BYTE_BITS);
        out[3] = (uint8_t)(msg_len & BYTE_MASK);
    }
    (void)memcpy(&out[head], msg, msg_len);
    out[head + msg_len] = (uint8_t)KNFC_TLV_TERMINATOR;
    *used = head + msg_len + 1U;
    return KODE_OK;
}

kode_status_t knfc_ndef_span(const uint8_t *data, size_t len, size_t *off,
                             size_t *msg_len)
{
    size_t i = 0U;

    if ( (NULL == data) || (NULL == off) || (NULL == msg_len) )
    {
        return KODE_DENIED;
    }
    while ( i < len )
    {
        uint8_t t = data[i];
        if ( TLV_NULL == t )
        {
            ++i;
            continue;
        }
        if ( ((uint8_t)KNFC_TLV_TERMINATOR == t) || ((i + 1U) >= len) )
        {
            return KODE_ERROR;
        }

        size_t l   = data[i + 1U];
        size_t hdr = TLV_HDR;
        if ( TLV_LONG_LEN == l )
        {
            if ( (i + 3U) >= len )
            {
                return KODE_ERROR;
            }
            l   = ((size_t)data[i + 2U] << BYTE_BITS) | (size_t)data[i + 3U];
            hdr = TLV_HDR_LONG;
        }
        if ( (uint8_t)KNFC_TLV_NDEF == t )
        {
            if ( 0U == l )
            {
                return KODE_ERROR;
            }
            *off     = i + hdr;
            *msg_len = l;
            return KODE_OK;
        }
        i += hdr + l;
    }
    return KODE_ERROR;
}

/**
 * @brief Say what a record carries, by its type and the head of its payload.
 *
 * A 'U' or a 'T' whose payload does not hold what the type promises, or that
 * is one piece of a chunked record, stays KNFC_REC_OTHER with its payload
 * whole.
 *
 * @param rec     In and out: the record, @c data and @c data_len its payload.
 * @param chunked Whether the payload goes on in the next record.
 */
static void record_classify(knfc_ndef_rec_t *rec, bool chunked)
{
    const bool known = (KNFC_TNF_WELL_KNOWN == rec->tnf) && (TYPE_LEN == rec->type_len)
                    && !chunked && (0U < rec->data_len);

    rec->kind   = KNFC_REC_OTHER;
    rec->prefix = "";
    if ( known && ((uint8_t)TYPE_URI == rec->type[0]) )
    {
        const uint8_t code = rec->data[0];

        rec->kind = KNFC_REC_URI;
        if ( (uint8_t)(sizeof(READ_PREFIXES) / sizeof(READ_PREFIXES[0])) > code )
        {
            rec->prefix = READ_PREFIXES[code];
        }
        rec->data      = &rec->data[1];
        rec->data_len -= 1U;
    }
    else if ( known && ((uint8_t)TYPE_TEXT == rec->type[0]) )
    {
        const uint8_t status = rec->data[0];
        const size_t  head   = 1U + (size_t)(status & TEXT_LANG_MASK);

        /* A UTF-16 text is not one a string can show. */
        if ( ((status & TEXT_UTF16) == 0U) && (head <= rec->data_len) )
        {
            rec->kind      = KNFC_REC_TEXT;
            rec->data      = &rec->data[head];
            rec->data_len -= head;
        }
    }
    else
    {
        /* Another type: the payload as it is. */
    }
}

kode_status_t knfc_ndef_next(const uint8_t *msg, size_t len, size_t *pos,
                             knfc_ndef_rec_t *rec)
{
    if ( (NULL == msg) || (NULL == pos) || (NULL == rec) )
    {
        return KODE_DENIED;
    }

    size_t p = *pos;
    if ( (p >= len) || ((len - p) < SHORT_HDR) )
    {
        return KODE_ERROR;
    }

    const uint8_t hdr      = msg[p];
    const size_t  type_len = msg[p + 1U];
    size_t        pay_len  = msg[p + 2U];
    size_t        id_len   = 0U;

    p += SHORT_HDR;
    if ( (hdr & HDR_SR_BIT) == 0U )
    {
        if ( (len - *pos) < LONG_HDR )
        {
            return KODE_ERROR;
        }
        for ( size_t i = 1U; LEN_BYTES > i; ++i )
        {
            pay_len = (pay_len << BYTE_BITS) | (size_t)msg[p];
            ++p;
        }
    }
    if ( (hdr & HDR_IL_BIT) != 0U )
    {
        if ( p >= len )
        {
            return KODE_ERROR;
        }
        id_len = msg[p];
        ++p;
    }
    /* Against what is left rather than by adding: a length that lies can be
     * big enough to wrap. */
    if ( ((type_len + id_len) > (len - p)) || (pay_len > ((len - p) - (type_len + id_len))) )
    {
        return KODE_ERROR;
    }

    rec->tnf      = (uint8_t)(hdr & HDR_TNF_MASK);
    rec->type     = &msg[p];
    rec->type_len = type_len;
    rec->data     = &msg[p + type_len + id_len];
    rec->data_len = pay_len;
    record_classify(rec, (hdr & HDR_CF_BIT) != 0U);
    *pos = p + type_len + id_len + pay_len;
    return KODE_OK;
}

/**
 * @brief Copy a link's prefix and the rest of it, or a text, as a string.
 *
 * @param rec A link or a text.
 * @param out Out: the string.
 * @param cap How many bytes @p out holds, terminator included.
 * @return KODE_OK, or KODE_NO_RESOURCES when it does not fit.
 */
static kode_status_t record_show(const knfc_ndef_rec_t *rec, char *out, size_t cap)
{
    const size_t pre = strlen(rec->prefix);

    if ( (pre + rec->data_len + 1U) > cap )
    {
        return KODE_NO_RESOURCES;
    }
    (void)memcpy(out, rec->prefix, pre);
    if ( 0U < rec->data_len )
    {
        (void)memcpy(&out[pre], rec->data, rec->data_len);
    }
    out[pre + rec->data_len] = '\0';
    return KODE_OK;
}

kode_status_t knfc_ndef_first(const uint8_t *msg, size_t len, char *out,
                              size_t cap, knfc_ndef_kind_t *kind)
{
    knfc_ndef_rec_t rec;
    size_t          pos = 0U;

    if ( (NULL == msg) || (NULL == out) || (0U == cap) )
    {
        return KODE_DENIED;
    }
    while ( KODE_OK == knfc_ndef_next(msg, len, &pos, &rec) )
    {
        if ( KNFC_REC_OTHER != rec.kind )
        {
            kode_status_t rc = record_show(&rec, out, cap);

            if ( (KODE_OK == rc) && (NULL != kind) )
            {
                *kind = KNFC_NDEF_TEXT;
                if ( KNFC_REC_URI == rec.kind )
                {
                    *kind = KNFC_NDEF_URI;
                }
            }
            return rc;
        }
    }
    return KODE_ERROR;
}

bool knfc_ndef_looks_like_uri(const char *s)
{
    if ( NULL == s )
    {
        return false;
    }
    if ( '\0' == s[0] )
    {
        return false;
    }

    /* An explicit prefix settles it; there is nothing to guess. */
    const char *rest = NULL;
    if ( uri_split(s, &rest) != 0U )
    {
        return true;
    }
    if ( same_ci(s, "www.", 4U) )
    {
        return true;
    }

    /* A domain has no spaces in it. */
    if ( (strchr(s, ' ') != NULL) || (strchr(s, '\t') != NULL) )
    {
        return false;
    }

    /* Two or more letters must follow the LAST dot. The last rather than the
     * first, so that "kode.diy/v30jul" is still a link; counting only the
     * leading letters is what keeps "3.14" and "192.168.1.1" out. */
    const char *dot = strrchr(s, '.');
    if ( (NULL == dot) || (dot == s) )
    {
        return false;
    }

    int letters = 0;
    for ( const char *p = dot + 1; '\0' != *p; ++p )
    {
        bool lower = ('a' <= *p) && ('z' >= *p);
        bool upper = ('A' <= *p) && ('Z' >= *p);
        if ( !lower && !upper )
        {
            break;   /* The TLD ends at a slash, a query or a digit. */
        }
        ++letters;
    }
    return 2 <= letters;
}
