/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_knfc_emu_img.c
 * @brief knfc_emu_img: the identity and Type-2 image an emulated card presents.
 */
#include <string.h>

#include "unity.h"

#include "knfc_emu_img.h"
#include "knfc_ndef.h"
#include "ndef_support.h"

/* ---- cloning an identity verbatim -------------------------------------- */

TEST_CASE("a coherent 4-byte card is presented exactly", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    card.uid[0] = 0xDCU;
    card.uid[1] = 0x99U;
    card.uid[2] = 0x70U;
    card.uid[3] = 0x44U;
    card.uid_len = 4U;
    card.atqa    = 0x0004U;   /* size bits 00: 4-byte UID */
    card.sak     = 0x08U;     /* Mifare Classic 1K */

    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));
    TEST_ASSERT_EQUAL_UINT8(4U, img.nfcid_len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(card.uid, img.nfcid, 4U);
    TEST_ASSERT_EQUAL_HEX8(0x04U, img.sens_res[0]);  /* LSB first */
    TEST_ASSERT_EQUAL_HEX8(0x00U, img.sens_res[1]);
    TEST_ASSERT_EQUAL_HEX8(0x08U, img.sak);
}

TEST_CASE("a coherent 7-byte card keeps its UID and SAK", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;
    const uint8_t uid[7] = { 0x04U, 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U };

    (void)memset(&card, 0, sizeof(card));
    (void)memcpy(card.uid, uid, 7U);
    card.uid_len = 7U;
    card.atqa    = 0x0044U;   /* size bits 01: 7-byte UID */
    card.sak     = 0x00U;

    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));
    TEST_ASSERT_EQUAL_UINT8(7U, img.nfcid_len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(uid, img.nfcid, 7U);
    TEST_ASSERT_EQUAL_HEX8(0x44U, img.sens_res[0]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, img.sens_res[1]);
}

TEST_CASE("a UID beginning with the cascade tag is corrected", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    card.uid[0] = 0x88U;     /* the cascade tag; never a real first UID byte */
    card.uid[1] = 0x01U;
    card.uid[2] = 0x02U;
    card.uid[3] = 0x03U;
    card.uid_len = 4U;
    card.atqa    = 0x0004U;
    card.sak     = 0x08U;

    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));
    TEST_ASSERT_EQUAL_HEX8(0x04U, img.nfcid[0]);
}

/* ---- synthesising a Type-2 tag for a link ------------------------------- */

TEST_CASE("an incoherent ATQA is not cloned but synthesised", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    /* A 4-byte UID carried with the double-size (7-byte) ATQA: the "link"
     * marker, which must present as a 7-byte Type-2 tag, not a broken clone. */
    card.uid[0] = 0x4BU;   /* 'K' */
    card.uid[1] = 0x4FU;   /* 'O' */
    card.uid[2] = 0x44U;   /* 'D' */
    card.uid[3] = 0x45U;   /* 'E' */
    card.uid_len = 4U;
    card.atqa    = 0x0044U;

    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));
    TEST_ASSERT_EQUAL_UINT8(7U, img.nfcid_len);
    TEST_ASSERT_EQUAL_HEX8(0x04U, img.nfcid[0]);   /* NXP manufacturer byte */
    TEST_ASSERT_EQUAL_HEX8(0x44U, img.sens_res[0]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, img.sens_res[1]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, img.sak);
}

TEST_CASE("uid_len 0 synthesises a 7-byte tag", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    card.uid_len = 0U;       /* present a link: no identity to clone */
    card.uri     = true;
    (void)snprintf(card.ndef, sizeof(card.ndef), "%s", "https://kode.diy");

    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));
    TEST_ASSERT_EQUAL_UINT8(7U, img.nfcid_len);
    TEST_ASSERT_EQUAL_HEX8(0x04U, img.nfcid[0]);
    TEST_ASSERT_EQUAL_HEX8(0x00U, img.sak);
}

/* ---- the Type-2 image bytes -------------------------------------------- */

TEST_CASE("the image carries the UID pages and their check bytes",
          "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;
    const uint8_t uid[7] = { 0x04U, 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U };

    (void)memset(&card, 0, sizeof(card));
    (void)memcpy(card.uid, uid, 7U);
    card.uid_len = 7U;
    card.atqa    = 0x0044U;

    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));
    TEST_ASSERT_EQUAL_UINT16(180U, img.t2t_len);
    /* Pages 0-2: UID with BCC0 = CT^u0^u1^u2 and BCC1 = u3^u4^u5^u6. */
    TEST_ASSERT_EQUAL_HEX8(uid[0], img.t2t[0]);
    TEST_ASSERT_EQUAL_HEX8(uid[2], img.t2t[2]);
    TEST_ASSERT_EQUAL_HEX8((uint8_t)(0x88U ^ uid[0] ^ uid[1] ^ uid[2]),
                           img.t2t[3]);
    TEST_ASSERT_EQUAL_HEX8(uid[3], img.t2t[4]);
    TEST_ASSERT_EQUAL_HEX8((uint8_t)(uid[3] ^ uid[4] ^ uid[5] ^ uid[6]),
                           img.t2t[8]);
    /* Page 3: the capability container. */
    TEST_ASSERT_EQUAL_HEX8(0xE1U, img.t2t[12]);
    TEST_ASSERT_EQUAL_HEX8(0x10U, img.t2t[13]);
}

TEST_CASE("the image NDEF area holds the encoded URI record", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    card.uid_len = 0U;
    card.uri     = true;
    (void)snprintf(card.ndef, sizeof(card.ndef), "%s", "https://kode.diy");

    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));

    /* The area starts with the NDEF-message TLV (0x03), and the record parses
     * back to the URI that went in. */
    TEST_ASSERT_EQUAL_HEX8(0x03U, img.t2t[KNFC_EMU_T2T_NDEF_OFF]);

    char  back[64];
    TEST_ASSERT_EQUAL(KODE_OK,
        ndef_support_show(&img.t2t[KNFC_EMU_T2T_NDEF_OFF],
                        (size_t)(KNFC_EMU_T2T_BYTES - KNFC_EMU_T2T_NDEF_OFF),
                        back, sizeof(back), NULL));
    TEST_ASSERT_EQUAL_STRING("https://kode.diy", back);
}

TEST_CASE("an empty message becomes a default Text record", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    card.uid_len = 0U;
    card.ndef[0] = '\0';

    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));

    char  back[64];
    TEST_ASSERT_EQUAL(KODE_OK,
        ndef_support_show(&img.t2t[KNFC_EMU_T2T_NDEF_OFF],
                        (size_t)(KNFC_EMU_T2T_BYTES - KNFC_EMU_T2T_NDEF_OFF),
                        back, sizeof(back), NULL));
    TEST_ASSERT_EQUAL_STRING("KODE", back);
}

/* ---- refusals ---------------------------------------------------------- */

TEST_CASE("a bad UID length is refused", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    card.uid_len = 5U;   /* not 0, 4 or 7 */

    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_emu_image_build(&card, &img));
}

TEST_CASE("a coherent 10-byte card is refused: the reader presents 4 or 7 bytes", "[knfc_emu_img]")
{
    knfc_emu_card_t  card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    card.uid_len = 10U;
    card.atqa    = 0x0084U;   /* size bits 10: 10-byte UID */

    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_emu_image_build(&card, &img));
}

TEST_CASE("a NULL argument is refused", "[knfc_emu_img]")
{
    knfc_emu_image_t img;
    knfc_emu_card_t  card;

    (void)memset(&card, 0, sizeof(card));
    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_emu_image_build(NULL, &img));
    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_emu_image_build(&card, NULL));
}

/* ---- a ready-made NDEF message ------------------------------------------ */
/* The three cases below are ported from kshell's own tests. */

TEST_CASE("a raw NDEF message is wrapped as it is, ahead of uri and ndef", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;
    /* A short-record MIME message: MB|ME|SR|TNF=2, type "a/b", payload "xyz". */
    const uint8_t msg[] = { 0xD2U, 0x03U, 0x03U, 'a', '/', 'b', 'x', 'y', 'z' };

    (void)memset(&card, 0, sizeof(card));
    card.uri = true;
    (void)strcpy(card.ndef, "https://ignored.example");
    (void)memcpy(card.raw, msg, sizeof(msg));
    card.raw_len = (uint16_t)sizeof(msg);

    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));
    TEST_ASSERT_EQUAL_HEX8(0x03U, img.t2t[KNFC_EMU_T2T_NDEF_OFF]);                 /* NDEF TLV */
    TEST_ASSERT_EQUAL_UINT8((uint8_t)sizeof(msg), img.t2t[KNFC_EMU_T2T_NDEF_OFF + 1U]);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(msg, &img.t2t[KNFC_EMU_T2T_NDEF_OFF + 2U], sizeof(msg));
    TEST_ASSERT_EQUAL_HEX8(0xFEU, img.t2t[KNFC_EMU_T2T_NDEF_OFF + 2U + sizeof(msg)]); /* terminator */
}

TEST_CASE("the longest raw message fits the NDEF area", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    (void)memset(card.raw, 0x55, KNFC_EMU_RAW_MAX);
    card.raw_len = (uint16_t)KNFC_EMU_RAW_MAX;
    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));
    /* A three-byte length, the message, and the terminator in the last byte of
     * an NTAG215's area. */
    TEST_ASSERT_EQUAL_HEX8(0x03U, img.t2t[KNFC_EMU_T2T_NDEF_OFF]);
    TEST_ASSERT_EQUAL_HEX8(0xFFU, img.t2t[KNFC_EMU_T2T_NDEF_OFF + 1U]);
    TEST_ASSERT_EQUAL_HEX8(0x01U, img.t2t[KNFC_EMU_T2T_NDEF_OFF + 2U]);
    TEST_ASSERT_EQUAL_HEX8(0xEBU, img.t2t[KNFC_EMU_T2T_NDEF_OFF + 3U]);
    TEST_ASSERT_EQUAL_HEX8(0x55U, img.t2t[KNFC_EMU_T2T_NDEF_OFF + 4U]);
    TEST_ASSERT_EQUAL_HEX8(0xFEU, img.t2t[KNFC_EMU_T2T_NDEF_OFF + 4U + KNFC_EMU_RAW_MAX]);
    TEST_ASSERT_EQUAL_UINT(KNFC_EMU_T2T_NDEF_OFF + 496U,
                           KNFC_EMU_T2T_NDEF_OFF + 4U + KNFC_EMU_RAW_MAX + 1U);
}

TEST_CASE("a zero raw_len keeps the old text behaviour", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&card, &img));
    TEST_ASSERT_EQUAL_HEX8(0x03U, img.t2t[KNFC_EMU_T2T_NDEF_OFF]);
}

TEST_CASE("a raw message over KNFC_EMU_RAW_MAX is refused", "[knfc_emu_img]")
{
    knfc_emu_card_t card;
    knfc_emu_image_t img;

    (void)memset(&card, 0, sizeof(card));
    card.raw_len = (uint16_t)(KNFC_EMU_RAW_MAX + 1U);
    TEST_ASSERT_EQUAL(KODE_DENIED, knfc_emu_image_build(&card, &img));
}

/* ---- which tag it is ----------------------------------------------------- */

/** @brief The image of a card carrying @p n bytes of ready-made message. */
static void image_of(size_t n, knfc_emu_image_t *img)
{
    static knfc_emu_card_t s_card;

    (void)memset(&s_card, 0, sizeof(s_card));
    (void)memset(s_card.raw, 0x55, n);
    s_card.raw_len = (uint16_t)n;
    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&s_card, img));
}

TEST_CASE("a message an NTAG213 holds makes a whole NTAG213", "[knfc_emu_img]")
{
    const uint8_t    version[] = { 0x00U, 0x04U, 0x04U, 0x02U, 0x01U, 0x00U, 0x0FU, 0x03U };
    const uint8_t    config[]  = { 0x00U, 0x00U, 0x00U, 0xBDU, 0x04U, 0x00U, 0x00U, 0xFFU,
                                   0x00U, 0x05U, 0x00U, 0x00U };
    knfc_emu_image_t img;

    image_of(141U, &img);
    TEST_ASSERT_EQUAL_UINT16(45U * 4U, img.t2t_len);
    TEST_ASSERT_EQUAL_HEX8(0x12U, img.t2t[14]);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(version, img.version, sizeof(version));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(config, &img.t2t[40U * 4U], sizeof(config));
}

TEST_CASE("a message past it makes a whole NTAG215", "[knfc_emu_img]")
{
    const uint8_t    version[] = { 0x00U, 0x04U, 0x04U, 0x02U, 0x01U, 0x00U, 0x11U, 0x03U };
    const uint8_t    config[]  = { 0x00U, 0x00U, 0x00U, 0xBDU, 0x04U, 0x00U, 0x00U, 0xFFU,
                                   0x00U, 0x05U, 0x00U, 0x00U };
    knfc_emu_image_t img;

    image_of(142U, &img);
    TEST_ASSERT_EQUAL_UINT16(135U * 4U, img.t2t_len);
    TEST_ASSERT_EQUAL_HEX8(0x3EU, img.t2t[14]);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(version, img.version, sizeof(version));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(config, &img.t2t[130U * 4U], sizeof(config));
}

TEST_CASE("a text of 255 characters is presented whole", "[knfc_emu_img]")
{
    static knfc_emu_card_t s_card;
    knfc_emu_image_t       img;
    char                   back[KNFC_EMU_NDEF_MAX + 1U];

    TEST_ASSERT_EQUAL_UINT(255U, KNFC_EMU_NDEF_MAX);
    (void)memset(&s_card, 0, sizeof(s_card));
    (void)memset(s_card.ndef, 'n', KNFC_EMU_NDEF_MAX);
    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&s_card, &img));
    TEST_ASSERT_EQUAL(KODE_OK,
        ndef_support_show(&img.t2t[KNFC_EMU_T2T_NDEF_OFF],
                        (size_t)img.t2t_len - KNFC_EMU_T2T_NDEF_OFF,
                        back, sizeof(back), NULL));
    TEST_ASSERT_EQUAL_STRING(s_card.ndef, back);

    s_card.uri = true;
    TEST_ASSERT_EQUAL(KODE_OK, knfc_emu_image_build(&s_card, &img));
    TEST_ASSERT_EQUAL(KODE_OK,
        ndef_support_show(&img.t2t[KNFC_EMU_T2T_NDEF_OFF],
                        (size_t)img.t2t_len - KNFC_EMU_T2T_NDEF_OFF,
                        back, sizeof(back), NULL));
    TEST_ASSERT_EQUAL_STRING(s_card.ndef, back);
}

/* ---- what it answers ------------------------------------------------------ */

TEST_CASE("a READ answers four pages, and goes round past the last", "[knfc_emu_img]")
{
    knfc_emu_image_t img;
    knfc_emu_reply_t r;
    const uint8_t    read4[]  = { 0x30U, 4U };
    const uint8_t    read44[] = { 0x30U, 44U };

    image_of(10U, &img);
    TEST_ASSERT_EQUAL(KNFC_EMU_ANSWER, knfc_emu_answer(&img, read4, sizeof(read4), &r));
    TEST_ASSERT_TRUE(r.read);
    TEST_ASSERT_EQUAL_UINT16(16U, r.len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(&img.t2t[16], r.data, 16U);

    TEST_ASSERT_EQUAL(KNFC_EMU_ANSWER, knfc_emu_answer(&img, read44, sizeof(read44), &r));
    TEST_ASSERT_EQUAL_UINT8_ARRAY(&img.t2t[44U * 4U], r.data, 4U);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(&img.t2t[0], &r.data[4], 12U);
}

TEST_CASE("a FAST_READ answers the pages asked, to the last one", "[knfc_emu_img]")
{
    knfc_emu_image_t img;
    knfc_emu_reply_t r;
    const uint8_t    all[]  = { 0x3AU, 0U, 134U };
    const uint8_t    over[] = { 0x3AU, 130U, 200U };
    const uint8_t    back[] = { 0x3AU, 9U, 8U };
    const uint8_t    out[]  = { 0x3AU, 135U, 140U };

    image_of(491U, &img);
    TEST_ASSERT_EQUAL(KNFC_EMU_ANSWER, knfc_emu_answer(&img, all, sizeof(all), &r));
    TEST_ASSERT_TRUE(r.read);
    TEST_ASSERT_EQUAL_UINT16(540U, r.len);
    TEST_ASSERT_EQUAL_PTR(img.t2t, r.data);

    TEST_ASSERT_EQUAL(KNFC_EMU_ANSWER, knfc_emu_answer(&img, over, sizeof(over), &r));
    TEST_ASSERT_EQUAL_UINT16(20U, r.len);
    TEST_ASSERT_EQUAL_PTR(&img.t2t[130U * 4U], r.data);

    TEST_ASSERT_EQUAL(KNFC_EMU_NO_ANSWER, knfc_emu_answer(&img, back, sizeof(back), &r));
    TEST_ASSERT_EQUAL(KNFC_EMU_NO_ANSWER, knfc_emu_answer(&img, out, sizeof(out), &r));
}

TEST_CASE("what an NTAG is asked besides its pages is answered", "[knfc_emu_img]")
{
    knfc_emu_image_t img;
    knfc_emu_reply_t r;
    const uint8_t    version[] = { 0x60U };
    const uint8_t    sig[]     = { 0x3CU, 0x00U };
    const uint8_t    count[]   = { 0x39U, 0x02U };
    const uint8_t    halt[]    = { 0x50U, 0x00U };
    const uint8_t    zeros[32] = { 0U };

    image_of(10U, &img);
    TEST_ASSERT_EQUAL(KNFC_EMU_ANSWER, knfc_emu_answer(&img, version, sizeof(version), &r));
    TEST_ASSERT_FALSE(r.read);
    TEST_ASSERT_EQUAL_UINT16(8U, r.len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(img.version, r.data, 8U);

    TEST_ASSERT_EQUAL(KNFC_EMU_ANSWER, knfc_emu_answer(&img, sig, sizeof(sig), &r));
    TEST_ASSERT_EQUAL_UINT16(32U, r.len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(zeros, r.data, 32U);

    TEST_ASSERT_EQUAL(KNFC_EMU_ANSWER, knfc_emu_answer(&img, count, sizeof(count), &r));
    TEST_ASSERT_EQUAL_UINT16(3U, r.len);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(zeros, r.data, 3U);

    TEST_ASSERT_EQUAL(KNFC_EMU_HALT, knfc_emu_answer(&img, halt, sizeof(halt), &r));
}

TEST_CASE("a command that is short, or not one, gets no answer", "[knfc_emu_img]")
{
    knfc_emu_image_t img;
    knfc_emu_reply_t r;
    const uint8_t    read[]  = { 0x30U };
    const uint8_t    fast[]  = { 0x3AU, 0U };
    const uint8_t    write[] = { 0xA2U, 4U, 1U, 2U, 3U, 4U };

    image_of(10U, &img);
    TEST_ASSERT_EQUAL(KNFC_EMU_NO_ANSWER, knfc_emu_answer(&img, read, sizeof(read), &r));
    TEST_ASSERT_EQUAL(KNFC_EMU_NO_ANSWER, knfc_emu_answer(&img, fast, sizeof(fast), &r));
    TEST_ASSERT_EQUAL(KNFC_EMU_NO_ANSWER, knfc_emu_answer(&img, write, sizeof(write), &r));
    TEST_ASSERT_EQUAL(KNFC_EMU_NO_ANSWER, knfc_emu_answer(&img, read, 0U, &r));
}
