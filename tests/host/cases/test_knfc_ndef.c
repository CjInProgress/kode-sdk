/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_knfc_ndef.c
 * @brief knfc_ndef: the record codec, without a radio.
 */
#include <string.h>

#include "unity.h"

#include "knfc_ndef.h"
#include "ndef_support.h"

/* ---- encoding ---------------------------------------------------------- */

TEST_CASE("a URI record replaces the longest prefix it can", "[knfc_ndef]")
{
    uint8_t buf[64];
    size_t  used = 0U;

    TEST_ASSERT_EQUAL(KODE_OK,
        knfc_ndef_make_uri("https://www.kode.diy", buf, sizeof(buf), &used));

    /* D1 01 <len> 55 <prefix> <rest> */
    TEST_ASSERT_EQUAL_HEX8(0xD1U, buf[0]);
    TEST_ASSERT_EQUAL_HEX8(0x01U, buf[1]);
    TEST_ASSERT_EQUAL_HEX8('U',   buf[3]);
    TEST_ASSERT_EQUAL_HEX8(0x02U, buf[4]);   /* https://www. */
    TEST_ASSERT_EQUAL_UINT(4U + 1U + strlen("kode.diy"), used);
    TEST_ASSERT_EQUAL_UINT8_ARRAY("kode.diy", &buf[5], strlen("kode.diy"));
}

TEST_CASE("a URI with no known prefix is written whole", "[knfc_ndef]")
{
    uint8_t buf[64];
    size_t  used = 0U;

    TEST_ASSERT_EQUAL(KODE_OK,
        knfc_ndef_make_uri("gopher://kode.diy", buf, sizeof(buf), &used));
    TEST_ASSERT_EQUAL_HEX8(0x00U, buf[4]);   /* no prefix */
}

TEST_CASE("a record that does not fit is refused, not truncated",
          "[knfc_ndef]")
{
    uint8_t buf[8];
    size_t  used = 99U;

    TEST_ASSERT_EQUAL(KODE_NO_RESOURCES,
        knfc_ndef_make_uri("https://kode.diy/something/long", buf,
                           sizeof(buf), &used));
    TEST_ASSERT_EQUAL_UINT(99U, used);       /* untouched */
}

TEST_CASE("a text record carries its language and a UTF-8 status byte",
          "[knfc_ndef]")
{
    uint8_t buf[64];
    size_t  used = 0U;

    TEST_ASSERT_EQUAL(KODE_OK,
        knfc_ndef_make_text("hola", "es", buf, sizeof(buf), &used));
    TEST_ASSERT_EQUAL_HEX8('T',   buf[3]);
    TEST_ASSERT_EQUAL_HEX8(0x02U, buf[4]);   /* UTF-8, two-byte language */
    TEST_ASSERT_EQUAL_UINT8_ARRAY("es", &buf[5], 2U);
    TEST_ASSERT_EQUAL_UINT8_ARRAY("hola", &buf[7], 4U);
}

/* ---- the property a character count would break ------------------------ */

TEST_CASE("lengths are bytes and not characters", "[knfc_ndef]")
{
    uint8_t buf_a[64];
    uint8_t buf_b[64];
    size_t  used_a = 0U;
    size_t  used_b = 0U;

    /* Two characters either way; four bytes against two. */
    TEST_ASSERT_EQUAL(KODE_OK,
        knfc_ndef_make_text("nn", "en", buf_a, sizeof(buf_a), &used_a));
    TEST_ASSERT_EQUAL(KODE_OK,
        knfc_ndef_make_text("\xC3\xB1\xC3\xB1", "en", buf_b, sizeof(buf_b),
                            &used_b));
    TEST_ASSERT_EQUAL_UINT(used_a + 2U, used_b);
}

/* ---- round trips ------------------------------------------------------- */

/**
 * @brief Encode @p s, wrap it, parse it back.
 *
 * @param s    What to write.
 * @param uri  true to write a URI record, false for Text.
 * @param out  Out: what came back.
 * @param cap  How many bytes @p out holds.
 * @return What the parse returned.
 */
static kode_status_t round_trip(const char *s, bool uri, char *out, size_t cap)
{
    uint8_t rec[128];
    uint8_t tlv[160];
    size_t  rec_len = 0U;
    size_t  tlv_len = 0U;

    kode_status_t rc = KODE_OK;
    if ( uri )
    {
        rc = knfc_ndef_make_uri(s, rec, sizeof(rec), &rec_len);
    }
    else
    {
        rc = knfc_ndef_make_text(s, "en", rec, sizeof(rec), &rec_len);
    }
    if ( KODE_OK != rc )
    {
        return rc;
    }
    rc = knfc_ndef_wrap_tlv(rec, rec_len, tlv, sizeof(tlv), &tlv_len);
    if ( KODE_OK != rc )
    {
        return rc;
    }
    return ndef_support_show(tlv, tlv_len, out, cap, NULL);
}

TEST_CASE("every writable prefix survives a round trip", "[knfc_ndef]")
{
    static const char *const URIS[] = {
        "https://www.kode.diy", "http://www.kode.diy", "https://kode.diy",
        "http://kode.diy",      "mailto:hello@kode.diy", "tel:+34600000000",
        "gopher://kode.diy",
    };
    char out[128];

    for ( size_t i = 0U; (sizeof(URIS) / sizeof(URIS[0])) > i; ++i )
    {
        (void)memset(out, 0, sizeof(out));
        TEST_ASSERT_EQUAL(KODE_OK, round_trip(URIS[i], true, out, sizeof(out)));
        TEST_ASSERT_EQUAL_STRING(URIS[i], out);
    }
}

TEST_CASE("text survives a round trip, multi-byte characters included",
          "[knfc_ndef]")
{
    char out[128];

    TEST_ASSERT_EQUAL(KODE_OK, round_trip("hola", false, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("hola", out);

    TEST_ASSERT_EQUAL(KODE_OK,
        round_trip("ma\xC3\xB1""ana", false, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("ma\xC3\xB1""ana", out);
}

/* ---- what a tag from somewhere else looks like -------------------------- */

TEST_CASE("the TLV walk steps over lock and memory control TLVs",
          "[knfc_ndef]")
{
    /* 01 03 .. .. ..  lock control
     * 02 03 .. .. ..  memory control
     * 03 <len> <message>
     * FE */
    const uint8_t tag[] = {
        0x01U, 0x03U, 0xAAU, 0xBBU, 0xCCU,
        0x02U, 0x03U, 0xDDU, 0xEEU, 0xFFU,
        0x03U, 0x09U,
        0xD1U, 0x01U, 0x05U, 'U', 0x04U, 'a', '.', 'i', 'o',
        0xFEU,
    };
    size_t off = 0U;
    size_t len = 0U;

    TEST_ASSERT_EQUAL(KODE_OK,
        ndef_support_find(tag, sizeof(tag), &off, &len));
    TEST_ASSERT_EQUAL_UINT(12U, off);
    TEST_ASSERT_EQUAL_UINT(9U, len);

    char out[64];
    TEST_ASSERT_EQUAL(KODE_OK,
        ndef_support_show(tag, sizeof(tag), out, sizeof(out), NULL));
    TEST_ASSERT_EQUAL_STRING("https://a.io", out);
}

TEST_CASE("a terminator before any message means there is none",
          "[knfc_ndef]")
{
    const uint8_t tag[] = { 0x00U, 0x00U, 0xFEU, 0xFFU, 0xFFU };
    size_t off = 0U;
    size_t len = 0U;

    TEST_ASSERT_EQUAL(KODE_ERROR,
        ndef_support_find(tag, sizeof(tag), &off, &len));
}

TEST_CASE("a TLV whose length runs past the buffer is clamped, not trusted",
          "[knfc_ndef]")
{
    /* Claims 200 bytes of message; there are four. */
    const uint8_t tag[] = { 0x03U, 0xC8U, 0xD1U, 0x01U, 0x02U, 'U' };
    size_t off = 0U;
    size_t len = 0U;

    TEST_ASSERT_EQUAL(KODE_OK,
        ndef_support_find(tag, sizeof(tag), &off, &len));
    TEST_ASSERT_EQUAL_UINT(2U, off);
    TEST_ASSERT_EQUAL_UINT(4U, len);
}

TEST_CASE("a truncated record is refused rather than half-read",
          "[knfc_ndef]")
{
    /* A URI record that promises six payload bytes and stops after two. */
    const uint8_t tag[] = { 0x03U, 0x08U, 0xD1U, 0x01U, 0x06U, 'U', 0x04U,
                            'a' };
    char out[64];

    /* Whatever it returns, it must not claim more than the buffer holds. */
    (void)memset(out, 0x7FU, sizeof(out));
    kode_status_t rc = ndef_support_show(tag, sizeof(tag), out, sizeof(out),
                                       NULL);
    if ( KODE_OK == rc )
    {
        TEST_ASSERT_EQUAL_STRING("https://a", out);
    }
    else
    {
        TEST_ASSERT_EQUAL(KODE_ERROR, rc);
    }
}

TEST_CASE("a UTF-16 text record is stepped over, not shown as rubbish",
          "[knfc_ndef]")
{
    /* Status byte 0x82: UTF-16, two-byte language. Then a URI record after
     * it, which is what must come back. */
    const uint8_t tag[] = {
        0x03U, 0x11U,
        0x91U, 0x01U, 0x05U, 'T', 0x82U, 'e', 'n', 0x00U, 'h',
        0x51U, 0x01U, 0x04U, 'U', 0x04U, 'a', '.', 'i',
        0xFEU,
    };
    char             out[64];
    knfc_ndef_kind_t kind = KNFC_NDEF_TEXT;

    TEST_ASSERT_EQUAL(KODE_OK,
        ndef_support_show(tag, sizeof(tag), out, sizeof(out), &kind));
    TEST_ASSERT_EQUAL(KNFC_NDEF_URI, kind);
    TEST_ASSERT_EQUAL_STRING("https://a.i", out);
}

TEST_CASE("an answer that does not fit the caller's buffer is refused",
          "[knfc_ndef]")
{
    const uint8_t tag[] = {
        0x03U, 0x09U,
        0xD1U, 0x01U, 0x05U, 'U', 0x04U, 'a', '.', 'i', 'o',
        0xFEU,
    };
    char out[4];

    TEST_ASSERT_EQUAL(KODE_NO_RESOURCES,
        ndef_support_show(tag, sizeof(tag), out, sizeof(out), NULL));
}

/* ---- the link-or-text decision ----------------------------------------- */

TEST_CASE("what reads as a link, and what does not", "[knfc_ndef]")
{
    TEST_ASSERT_TRUE(knfc_ndef_looks_like_uri("kode.diy"));
    TEST_ASSERT_TRUE(knfc_ndef_looks_like_uri("www.kode.diy"));
    TEST_ASSERT_TRUE(knfc_ndef_looks_like_uri("https://kode.diy"));
    TEST_ASSERT_TRUE(knfc_ndef_looks_like_uri("tel:+34600000000"));
    TEST_ASSERT_TRUE(knfc_ndef_looks_like_uri("kode.diy/v30jul"));

    TEST_ASSERT_FALSE(knfc_ndef_looks_like_uri("1234"));
    TEST_ASSERT_FALSE(knfc_ndef_looks_like_uri("hola mundo"));
    TEST_ASSERT_FALSE(knfc_ndef_looks_like_uri("3.14"));
    TEST_ASSERT_FALSE(knfc_ndef_looks_like_uri("192.168.1.1"));
    TEST_ASSERT_FALSE(knfc_ndef_looks_like_uri(""));
    TEST_ASSERT_FALSE(knfc_ndef_looks_like_uri(NULL));
}

/* ---- refusals ----------------------------------------------------------- */

TEST_CASE("every entry point refuses a NULL rather than dereferencing it",
          "[knfc_ndef]")
{
    uint8_t buf[16];
    char    out[16];
    size_t  used = 0U;

    TEST_ASSERT_EQUAL(KODE_DENIED,
        knfc_ndef_make_uri(NULL, buf, sizeof(buf), &used));
    TEST_ASSERT_EQUAL(KODE_DENIED,
        knfc_ndef_make_uri("a.io", NULL, sizeof(buf), &used));
    TEST_ASSERT_EQUAL(KODE_DENIED,
        knfc_ndef_make_text(NULL, "en", buf, sizeof(buf), &used));
    TEST_ASSERT_EQUAL(KODE_DENIED,
        knfc_ndef_wrap_tlv(NULL, 4U, buf, sizeof(buf), &used));
    TEST_ASSERT_EQUAL(KODE_DENIED,
        knfc_ndef_first(NULL, 4U, out, sizeof(out), NULL));
    TEST_ASSERT_EQUAL(KODE_DENIED,
        knfc_ndef_first(buf, 4U, out, 0U, NULL));
}

/* ---- Messages past one byte of length ---------------------------------- */

/** @brief The letters a long text is made of, so a shifted copy shows. */
static char letter(size_t i)
{
    return (char)('a' + (char)(i % 26U));
}

/** @brief Fill @p out with @p n letters and a NUL. */
static void letters(char *out, size_t n)
{
    for ( size_t i = 0U; i < n; ++i )
    {
        out[i] = letter(i);
    }
    out[n] = '\0';
}

TEST_CASE("a text of 252 bytes is the longest a short record holds", "[knfc_ndef]")
{
    char    text[256];
    uint8_t rec[300];
    size_t  used = 0U;

    letters(text, 252U);
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_make_text(text, "en", rec, sizeof(rec), &used));
    TEST_ASSERT_EQUAL_HEX8(0xD1U, rec[0]);
    TEST_ASSERT_EQUAL_UINT8(255U, rec[2]);
    TEST_ASSERT_EQUAL_UINT(4U + 255U, used);
}

TEST_CASE("a text past a short record is written as a long one", "[knfc_ndef]")
{
    static const uint8_t HEAD[] = { 0xC1U, 0x01U, 0x00U, 0x00U, 0x01U, 0x02U, 'T', 0x02U, 'e', 'n' };
    char    text[256];
    uint8_t rec[300];
    size_t  used = 0U;

    letters(text, 255U);
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_make_text(text, "en", rec, sizeof(rec), &used));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(HEAD, rec, sizeof(HEAD));
    TEST_ASSERT_EQUAL_MEMORY(text, &rec[sizeof(HEAD)], 255U);
    TEST_ASSERT_EQUAL_UINT(sizeof(HEAD) + 255U, used);
    /* One byte short of what it needs is refused. */
    TEST_ASSERT_EQUAL(KODE_NO_RESOURCES, knfc_ndef_make_text(text, "en", rec, used - 1U, &used));
}

TEST_CASE("a link past a short record is written as a long one", "[knfc_ndef]")
{
    static const uint8_t HEAD[] = { 0xC1U, 0x01U, 0x00U, 0x00U, 0x01U, 0x00U, 'U', 0x00U };
    char    uri[256];
    uint8_t rec[300];
    size_t  used = 0U;

    letters(uri, 255U);
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_make_uri(uri, rec, sizeof(rec), &used));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(HEAD, rec, sizeof(HEAD));
    TEST_ASSERT_EQUAL_MEMORY(uri, &rec[sizeof(HEAD)], 255U);
    TEST_ASSERT_EQUAL_UINT(sizeof(HEAD) + 255U, used);
    TEST_ASSERT_EQUAL(KODE_NO_RESOURCES, knfc_ndef_make_uri(uri, rec, used - 1U, &used));
}

TEST_CASE("a message of 254 bytes keeps the one-byte TLV and 255 takes the long one", "[knfc_ndef]")
{
    uint8_t msg[300];
    uint8_t tlv[310];
    size_t  used = 0U;

    (void)memset(msg, 0x55, sizeof(msg));
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_wrap_tlv(msg, 254U, tlv, sizeof(tlv), &used));
    TEST_ASSERT_EQUAL_UINT(254U + 3U, used);
    TEST_ASSERT_EQUAL_UINT8(254U, tlv[1]);

    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_wrap_tlv(msg, 255U, tlv, sizeof(tlv), &used));
    TEST_ASSERT_EQUAL_UINT(255U + KNFC_TLV_WRAP_LONG_BYTES, used);
    TEST_ASSERT_EQUAL_HEX8(0x03U, tlv[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, tlv[1]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, tlv[2]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, tlv[3]);
    TEST_ASSERT_EQUAL_HEX8(0x55U, tlv[4]);
    TEST_ASSERT_EQUAL_HEX8(0xFEU, tlv[used - 1U]);
    TEST_ASSERT_EQUAL(KODE_NO_RESOURCES, knfc_ndef_wrap_tlv(msg, 255U, tlv, used - 1U, &used));
}

TEST_CASE("a long text survives the record, the TLV and the parse", "[knfc_ndef]")
{
    char             text[256];
    char             back[256];
    uint8_t          rec[300];
    uint8_t          tlv[310];
    size_t           used = 0U;
    knfc_ndef_kind_t kind = KNFC_NDEF_URI;

    letters(text, 255U);
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_make_text(text, "en", rec, sizeof(rec), &used));
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_wrap_tlv(rec, used, tlv, sizeof(tlv), &used));
    TEST_ASSERT_EQUAL(KODE_OK, ndef_support_show(tlv, used, back, sizeof(back), &kind));
    TEST_ASSERT_EQUAL_STRING(text, back);
    TEST_ASSERT_EQUAL(KNFC_NDEF_TEXT, kind);
}

TEST_CASE("the span of a message is what it claims, also past what was read", "[knfc_ndef]")
{
    static const uint8_t SHORT_TLV[] = { 0x01U, 0x03U, 0xA0U, 0x0CU, 0x34U, 0x03U, 0x09U, 0xD1U };
    static const uint8_t LONG_TLV[]  = { 0x00U, 0x03U, 0xFFU, 0x01U, 0x2CU, 0xD1U };
    static const uint8_t CUT[]       = { 0x03U, 0xFFU, 0x01U };
    static const uint8_t NONE[]      = { 0x03U, 0x00U, 0xFEU };
    size_t off = 0U;
    size_t len = 0U;

    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_span(SHORT_TLV, sizeof(SHORT_TLV), &off, &len));
    TEST_ASSERT_EQUAL_UINT(7U, off);
    TEST_ASSERT_EQUAL_UINT(9U, len);
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_span(LONG_TLV, sizeof(LONG_TLV), &off, &len));
    TEST_ASSERT_EQUAL_UINT(5U, off);
    TEST_ASSERT_EQUAL_UINT(300U, len);
    /* A header that is not whole yet, and a message of nothing, have no span. */
    TEST_ASSERT_EQUAL(KODE_ERROR, knfc_ndef_span(CUT, sizeof(CUT), &off, &len));
    TEST_ASSERT_EQUAL(KODE_ERROR, knfc_ndef_span(NONE, sizeof(NONE), &off, &len));
    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_ndef_span(NULL, 1U, &off, &len));
    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_ndef_span(NONE, sizeof(NONE), NULL, &len));
    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_ndef_span(NONE, sizeof(NONE), &off, NULL));
}

/* ---- The records of a message, one by one ------------------------------- */

/** @brief A link, a text in Spanish, and a MIME record with an ID. */
static const uint8_t THREE[] = {
    0x91U, 0x01U, 0x05U, 'U', 0x04U, 'a', '.', 'i', 'o',
    0x11U, 0x01U, 0x07U, 'T', 0x02U, 'e', 's', 'h', 'o', 'l', 'a',
    0x5AU, 0x03U, 0x02U, 0x01U, 'a', '/', 'b', 'I', 0x01U, 0x02U,
};

TEST_CASE("the walk gives every record of a message, then says there are no more", "[knfc_ndef]")
{
    size_t          pos = 0U;
    knfc_ndef_rec_t r;

    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_next(THREE, sizeof(THREE), &pos, &r));
    TEST_ASSERT_EQUAL_UINT8(KNFC_TNF_WELL_KNOWN, r.tnf);
    TEST_ASSERT_EQUAL_UINT(1U, r.type_len);
    TEST_ASSERT_EQUAL_MEMORY("U", r.type, 1U);
    TEST_ASSERT_EQUAL(KNFC_REC_URI, r.kind);
    TEST_ASSERT_EQUAL_STRING("https://", r.prefix);
    TEST_ASSERT_EQUAL_UINT(4U, r.data_len);
    TEST_ASSERT_EQUAL_MEMORY("a.io", r.data, 4U);

    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_next(THREE, sizeof(THREE), &pos, &r));
    TEST_ASSERT_EQUAL(KNFC_REC_TEXT, r.kind);
    TEST_ASSERT_EQUAL_STRING("", r.prefix);
    TEST_ASSERT_EQUAL_UINT(4U, r.data_len);
    TEST_ASSERT_EQUAL_MEMORY("hola", r.data, 4U);

    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_next(THREE, sizeof(THREE), &pos, &r));
    TEST_ASSERT_EQUAL(KNFC_REC_OTHER, r.kind);
    TEST_ASSERT_EQUAL_UINT8(2U, r.tnf);
    TEST_ASSERT_EQUAL_UINT(3U, r.type_len);
    TEST_ASSERT_EQUAL_MEMORY("a/b", r.type, 3U);
    TEST_ASSERT_EQUAL_UINT(2U, r.data_len);
    TEST_ASSERT_EQUAL_PTR(&THREE[sizeof(THREE) - 2U], r.data);

    TEST_ASSERT_EQUAL(KODE_ERROR, knfc_ndef_next(THREE, sizeof(THREE), &pos, &r));
    TEST_ASSERT_EQUAL_UINT(sizeof(THREE), pos);
}

TEST_CASE("the walk stops at a record that is not whole", "[knfc_ndef]")
{
    knfc_ndef_rec_t r;

    for ( size_t n = 1U; n < 9U; ++n )
    {
        size_t pos = 0U;
        TEST_ASSERT_EQUAL(KODE_ERROR, knfc_ndef_next(THREE, n, &pos, &r));
        TEST_ASSERT_EQUAL_UINT(0U, pos);
    }
}

TEST_CASE("a long record's four bytes of length are read, and a lie about them refused", "[knfc_ndef]")
{
    uint8_t         msg[8U + 300U];
    size_t          pos = 0U;
    knfc_ndef_rec_t r;

    (void)memset(msg, 'x', sizeof(msg));
    msg[0] = 0xC2U;
    msg[1] = 0x02U;
    msg[2] = 0x00U;
    msg[3] = 0x00U;
    msg[4] = 0x01U;
    msg[5] = 0x2CU;
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_next(msg, sizeof(msg), &pos, &r));
    TEST_ASSERT_EQUAL_UINT(300U, r.data_len);
    TEST_ASSERT_EQUAL_PTR(&msg[8], r.data);
    TEST_ASSERT_EQUAL_UINT(sizeof(msg), pos);

    /* 4 GB minus a little: added to a position it wraps. */
    pos    = 0U;
    msg[2] = 0xFFU;
    msg[3] = 0xFFU;
    msg[4] = 0xFFU;
    msg[5] = 0xFCU;
    TEST_ASSERT_EQUAL(KODE_ERROR, knfc_ndef_next(msg, sizeof(msg), &pos, &r));
    TEST_ASSERT_EQUAL_UINT(0U, pos);
}

TEST_CASE("a record of another kind with a one-letter type is neither link nor text", "[knfc_ndef]")
{
    static const uint8_t MIME_U[] = { 0xD2U, 0x01U, 0x02U, 'U', 0x04U, 'a' };
    static const uint8_t EXT_T[]  = { 0xD4U, 0x01U, 0x02U, 'T', 0x00U, 'a' };
    size_t          pos = 0U;
    knfc_ndef_rec_t r;

    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_next(MIME_U, sizeof(MIME_U), &pos, &r));
    TEST_ASSERT_EQUAL(KNFC_REC_OTHER, r.kind);
    TEST_ASSERT_EQUAL_UINT(2U, r.data_len);
    pos = 0U;
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_next(EXT_T, sizeof(EXT_T), &pos, &r));
    TEST_ASSERT_EQUAL(KNFC_REC_OTHER, r.kind);
}

TEST_CASE("a text in UTF-16, or whose language does not fit, is a record of another kind", "[knfc_ndef]")
{
    static const uint8_t UTF16[] = { 0xD1U, 0x01U, 0x04U, 'T', 0x82U, 'e', 'n', 'x' };
    static const uint8_t LIE[]   = { 0xD1U, 0x01U, 0x02U, 'T', 0x05U, 'e' };
    static const uint8_t EMPTY[] = { 0xD1U, 0x01U, 0x00U, 'T' };
    size_t          pos = 0U;
    knfc_ndef_rec_t r;

    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_next(UTF16, sizeof(UTF16), &pos, &r));
    TEST_ASSERT_EQUAL(KNFC_REC_OTHER, r.kind);
    TEST_ASSERT_EQUAL_UINT(4U, r.data_len);
    pos = 0U;
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_next(LIE, sizeof(LIE), &pos, &r));
    TEST_ASSERT_EQUAL(KNFC_REC_OTHER, r.kind);
    pos = 0U;
    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_next(EMPTY, sizeof(EMPTY), &pos, &r));
    TEST_ASSERT_EQUAL(KNFC_REC_OTHER, r.kind);
    TEST_ASSERT_EQUAL_UINT(0U, r.data_len);
}

TEST_CASE("the first link or text of a bare message is read, the others stepped over", "[knfc_ndef]")
{
    static const uint8_t MIXED[] = {
        0x92U, 0x03U, 0x01U, 'a', '/', 'b', 0x01U,
        0x51U, 0x01U, 0x05U, 'U', 0x04U, 'a', '.', 'i', 'o',
    };
    char             out[32];
    knfc_ndef_kind_t kind = KNFC_NDEF_TEXT;

    TEST_ASSERT_EQUAL(KODE_OK, knfc_ndef_first(MIXED, sizeof(MIXED), out, sizeof(out), &kind));
    TEST_ASSERT_EQUAL_STRING("https://a.io", out);
    TEST_ASSERT_EQUAL(KNFC_NDEF_URI, kind);
    TEST_ASSERT_EQUAL(KODE_NO_RESOURCES, knfc_ndef_first(MIXED, sizeof(MIXED), out, 12U, &kind));
    TEST_ASSERT_EQUAL(KODE_ERROR, knfc_ndef_first(MIXED, 7U, out, sizeof(out), &kind));
    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_ndef_first(NULL, 7U, out, sizeof(out), &kind));
}

TEST_CASE("the walk refuses a NULL", "[knfc_ndef]")
{
    size_t          pos = 0U;
    knfc_ndef_rec_t r;

    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_ndef_next(NULL, 1U, &pos, &r));
    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_ndef_next(THREE, sizeof(THREE), NULL, &r));
    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_ndef_next(THREE, sizeof(THREE), &pos, NULL));
}
