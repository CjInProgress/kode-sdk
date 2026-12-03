/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file knfc_emu_img.c
 * @brief Build the identity and Type-2 image an emulated NFC-A card presents.
 */
#include "knfc_emu_img.h"

#include <string.h>

#include "knfc_ndef.h"

/** @brief ISO 14443-3 cascade tag; never the first byte of a real UID. */
#define KNFC_EMU_CT       0x88U
/** @brief NXP manufacturer byte, the first of a synthesised UID. */
#define KNFC_EMU_NXP      0x04U
/** @brief SENS_RES size bits (bits 7:6): 4-byte UID. */
#define KNFC_EMU_SIZE_4   0x00U
/** @brief SENS_RES size bits: 7-byte (double) UID. */
#define KNFC_EMU_SIZE_7   0x40U

/** @brief The capability container's size byte counts this many bytes. */
#define KNFC_EMU_CC_UNIT    8U
/** @brief Where that byte is in the image. */
#define KNFC_EMU_CC_SIZE    14U
/** @brief Pages of an NTAG213. */
#define KNFC_EMU_PAGES_213  45U
/** @brief GET_VERSION's size byte for an NTAG213, and for an NTAG215. */
#define KNFC_EMU_VER_213    0x0FU
#define KNFC_EMU_VER_215    0x11U
/** @brief Where it is in GET_VERSION's answer. */
#define KNFC_EMU_VER_SIZE   6U
/** @brief A tag's last five pages are its dynamic lock and its configuration. */
#define KNFC_EMU_TAIL_PAGES  5U
/** @brief The three of them that are not zero in a tag fresh from the factory. */
#define KNFC_EMU_TAIL_BYTES  12U

/* The commands a reader gives an NTAG. */
#define KNFC_EMU_CMD_READ       0x30U  /**< Four pages from one.        */
#define KNFC_EMU_CMD_READ_CNT   0x39U  /**< The read counter.           */
#define KNFC_EMU_CMD_FAST_READ  0x3AU  /**< The pages from one to one.  */
#define KNFC_EMU_CMD_READ_SIG   0x3CU  /**< The maker's signature.      */
#define KNFC_EMU_CMD_HALT       0x50U  /**< Sleep.                      */
#define KNFC_EMU_CMD_VERSION    0x60U  /**< Which tag this is.          */

/** @brief Bytes of a READ's and a READ_SIG's, READ_CNT's and HALT's command. */
#define KNFC_EMU_CMD_2          2U
/** @brief Bytes of a FAST_READ's command. */
#define KNFC_EMU_CMD_3          3U
/** @brief Pages a READ answers. */
#define KNFC_EMU_READ_PAGES     4U
/** @brief Bytes of a READ_CNT answer. */
#define KNFC_EMU_CNT_BYTES      3U
_Static_assert((KNFC_EMU_READ_PAGES * KNFC_EMU_PAGE_BYTES) <= KNFC_EMU_REPLY_BYTES,
               "a READ's answer fits the reply");
_Static_assert(KNFC_EMU_VERSION_BYTES <= KNFC_EMU_REPLY_BYTES, "a GET_VERSION's does");

/**
 * @brief Whether @p card names an identity coherent enough to present verbatim.
 *
 * A clone is only presented as itself when the UID length is one the standard
 * allows and the SENS_RES carries the matching size bits: a mismatch is the
 * "present a link" path, which passes a 4-byte 'KODE' marker with the
 * double-size ATQA on purpose, and must take the synthesised branch instead.
 *
 * @param card The request.
 * @return true when the identity is coherent and should be cloned exactly.
 */
static bool card_is_exact(const knfc_emu_card_t *card)
{
    uint8_t want;

    if ( 4U == card->uid_len )
    {
        want = KNFC_EMU_SIZE_4;
    }
    else if ( 7U == card->uid_len )
    {
        want = KNFC_EMU_SIZE_7;
    }
    else
    {
        return false;
    }
    if ( 0U == card->atqa )
    {
        return false;
    }
    return (uint8_t)(card->atqa & 0xC0U) == want;
}

/**
 * @brief The 7-byte UID the Type-2 image carries, whatever was cloned.
 *
 * The image is what a phone reads with a plain Type-2 READ, and a Type-2 tag
 * has a 7-byte UID, so a cloned 4-byte identity still gets a 7-byte
 * image UID that embeds it. A first byte of 0x88 is replaced: it is the
 * cascade tag and never a real UID byte.
 *
 * @param card The request.
 * @param uid7 Out: seven bytes.
 */
static void image_uid7(const knfc_emu_card_t *card, uint8_t uid7[7])
{
    if ( 7U == card->uid_len )
    {
        (void)memcpy(uid7, card->uid, 7U);
    }
    else
    {
        uid7[0] = KNFC_EMU_NXP;
        uid7[1] = card->uid[0];
        uid7[2] = card->uid[1];
        uid7[3] = card->uid[2];
        uid7[4] = card->uid[3];
        uid7[5] = (uint8_t)'K';
        uid7[6] = (uint8_t)'D';
    }
    if ( KNFC_EMU_CT == uid7[0] )
    {
        uid7[0] = KNFC_EMU_NXP;
    }
}

/**
 * @brief Lay the fixed Type-2 structure into @p t2t: UID pages, BCCs, the
 *        capability container.
 *
 * @param t2t  The image, at least KNFC_EMU_T2T_BYTES.
 * @param uid7 The seven-byte image UID.
 */
static void image_header(uint8_t *t2t, const uint8_t uid7[7])
{
    (void)memset(t2t, 0, KNFC_EMU_T2T_BYTES);

    /* Pages 0-2: UID and its two check bytes. */
    t2t[0] = uid7[0];
    t2t[1] = uid7[1];
    t2t[2] = uid7[2];
    t2t[3] = (uint8_t)(KNFC_EMU_CT ^ uid7[0] ^ uid7[1] ^ uid7[2]); /* BCC0 */
    t2t[4] = uid7[3];
    t2t[5] = uid7[4];
    t2t[6] = uid7[5];
    t2t[7] = uid7[6];
    t2t[8] = (uint8_t)(uid7[3] ^ uid7[4] ^ uid7[5] ^ uid7[6]);     /* BCC1 */
    t2t[9] = 0x48U;   /* internal byte, as an NTAG reports it */

    /* Page 3: capability container - NDEF-capable, read/write; its size byte
     * is image_kind()'s. */
    t2t[12] = 0xE1U;
    t2t[13] = 0x10U;
    t2t[15] = 0x00U;
}

/**
 * @brief Make the image the smallest tag that holds its TLV: the size in its
 *        capability container, its last pages, what GET_VERSION says.
 *
 * @param img  The image, its message in place.
 * @param used Bytes of the message's TLV.
 */
static void image_kind(knfc_emu_image_t *img, size_t used)
{
    /* A tag's configuration fresh from the factory, its last pages but two: the dynamic lock,
     * MIRROR and AUTH0 (no page asks for a password), ACCESS. */
    static const uint8_t s_tail[KNFC_EMU_TAIL_BYTES] = {
        0x00U, 0x00U, 0x00U, 0xBDU, 0x04U, 0x00U, 0x00U, 0xFFU,
        0x00U, 0x05U, 0x00U, 0x00U
    };
    /* What an NTAG213 answers to GET_VERSION. */
    static const uint8_t s_version[KNFC_EMU_VERSION_BYTES] = {
        0x00U, 0x04U, 0x04U, 0x02U, 0x01U, 0x00U, KNFC_EMU_VER_213, 0x03U
    };
    size_t pages = KNFC_EMU_PAGES_213;
    size_t area  = KNFC_EMU_AREA_213;

    (void)memcpy(img->version, s_version, sizeof(img->version));
    if ( (size_t)KNFC_EMU_AREA_213 < used )
    {
        pages = KNFC_EMU_T2T_PAGES;
        area  = KNFC_EMU_AREA_215;
        img->version[KNFC_EMU_VER_SIZE] = KNFC_EMU_VER_215;
    }
    img->t2t[KNFC_EMU_CC_SIZE] = (uint8_t)(area / KNFC_EMU_CC_UNIT);
    (void)memcpy(&img->t2t[(pages - KNFC_EMU_TAIL_PAGES) * KNFC_EMU_PAGE_BYTES], s_tail,
                 sizeof(s_tail));
    img->t2t_len = (uint16_t)(pages * KNFC_EMU_PAGE_BYTES);
}

kode_status_t knfc_emu_image_build(const knfc_emu_card_t *card,
                                   knfc_emu_image_t *out)
{
    if ( (NULL == card) || (NULL == out) )
    {
        return KODE_DENIED;
    }
    if ( (0U != card->uid_len) && (4U != card->uid_len)
        && (7U != card->uid_len) )
    {
        return KODE_DENIED;
    }
    if ( KNFC_EMU_RAW_MAX < card->raw_len )
    {
        return KODE_DENIED;
    }

    (void)memset(out, 0, sizeof(*out));

    uint8_t uid7[7];
    image_uid7(card, uid7);

    /* The presented identity: the cloned one when it is coherent, otherwise
     * the synthesised 7-byte Type-2 tag. */
    if ( card_is_exact(card) )
    {
        (void)memcpy(out->nfcid, card->uid, card->uid_len);
        if ( KNFC_EMU_CT == out->nfcid[0] )
        {
            out->nfcid[0] = KNFC_EMU_NXP;
        }
        out->nfcid_len   = card->uid_len;
        out->sens_res[0] = (uint8_t)(card->atqa & 0xFFU);
        out->sens_res[1] = (uint8_t)(card->atqa >> 8);
        out->sak         = card->sak;
    }
    else
    {
        (void)memcpy(out->nfcid, uid7, 7U);
        out->nfcid_len   = 7U;
        out->sens_res[0] = 0x44U;   /* SENS_RES 0x0044: double-size Type-2 */
        out->sens_res[1] = 0x00U;
        out->sak         = 0x00U;   /* no ISO-DEP, no Mifare auth */
    }

    /* The Type-2 image: fixed header, then the NDEF message. */
    image_header(out->t2t, uid7);

    uint8_t        rec[KNFC_EMU_NDEF_MAX + KNFC_NDEF_REC_HEAD_MAX + KNFC_NDEF_PAY_HEAD_MAX];
    const uint8_t *msg     = rec;
    size_t         rec_len = 0U;
    kode_status_t  rc      = KODE_OK;
    if ( 0U != card->raw_len )
    {
        /* A message the caller built - a vCard, a Wi-Fi credential - goes
         * into the TLV as it is. */
        msg     = card->raw;
        rec_len = card->raw_len;
    }
    else if ( card->uri )
    {
        rc = knfc_ndef_make_uri(card->ndef, rec, sizeof(rec), &rec_len);
    }
    else
    {
        const char *text = card->ndef;
        if ( '\0' == text[0] )
        {
            text = "KODE";
        }
        rc = knfc_ndef_make_text(text, "en", rec, sizeof(rec), &rec_len);
    }
    if ( KODE_OK != rc )
    {
        return rc;
    }

    size_t used = 0U;
    rc = knfc_ndef_wrap_tlv(msg, rec_len, &out->t2t[KNFC_EMU_T2T_NDEF_OFF],
                            KNFC_EMU_AREA_215, &used);
    if ( KODE_OK != rc )
    {
        return rc;
    }

    image_kind(out, used);
    return KODE_OK;
}

/**
 * @brief A READ's answer: four pages, going round past the last one.
 *
 * @param img  The image.
 * @param page The first page.
 * @param out  Out: the answer.
 */
static void answer_read(const knfc_emu_image_t *img, uint8_t page, knfc_emu_reply_t *out)
{
    for ( size_t i = 0U; KNFC_EMU_READ_PAGES > i; ++i )
    {
        size_t at = (((size_t)page + i) * KNFC_EMU_PAGE_BYTES) % img->t2t_len;

        (void)memcpy(&out->buf[i * KNFC_EMU_PAGE_BYTES], &img->t2t[at], KNFC_EMU_PAGE_BYTES);
    }
    out->data = out->buf;
    out->len  = (uint16_t)(KNFC_EMU_READ_PAGES * KNFC_EMU_PAGE_BYTES);
    out->read = true;
}

/**
 * @brief A FAST_READ's answer: the pages from one to another, or to the last.
 *
 * @param img   The image.
 * @param first The first page.
 * @param last  The last one asked.
 * @param out   Out: the answer. Written only on KNFC_EMU_ANSWER.
 * @return KNFC_EMU_ANSWER, or KNFC_EMU_NO_ANSWER when there is no such page.
 */
static knfc_emu_act_t answer_fast_read(const knfc_emu_image_t *img, uint8_t first,
                                       uint8_t last, knfc_emu_reply_t *out)
{
    size_t start = (size_t)first * KNFC_EMU_PAGE_BYTES;
    size_t end   = ((size_t)last + 1U) * KNFC_EMU_PAGE_BYTES;

    if ( (size_t)img->t2t_len < end )
    {
        end = img->t2t_len;
    }
    if ( end <= start )
    {
        return KNFC_EMU_NO_ANSWER;
    }
    out->data = &img->t2t[start];
    out->len  = (uint16_t)(end - start);
    out->read = true;
    return KNFC_EMU_ANSWER;
}

/**
 * @brief Answer with the first @p n bytes of the reply's own buffer.
 *
 * @param out The answer, its buffer filled.
 * @param n   How many.
 */
static void answer_buf(knfc_emu_reply_t *out, size_t n)
{
    out->data = out->buf;
    out->len  = (uint16_t)n;
    out->read = false;
}

knfc_emu_act_t knfc_emu_answer(const knfc_emu_image_t *img, const uint8_t *cmd,
                               size_t n, knfc_emu_reply_t *out)
{
    knfc_emu_act_t act = KNFC_EMU_NO_ANSWER;

    if ( 0U == n )
    {
        return act;
    }
    if ( KNFC_EMU_CMD_VERSION == cmd[0] )
    {
        (void)memcpy(out->buf, img->version, sizeof(img->version));
        answer_buf(out, sizeof(img->version));
        act = KNFC_EMU_ANSWER;
    }
    else if ( (KNFC_EMU_CMD_FAST_READ == cmd[0]) && (KNFC_EMU_CMD_3 <= n) )
    {
        act = answer_fast_read(img, cmd[1], cmd[2], out);
    }
    else if ( KNFC_EMU_CMD_2 > n )
    {
        /* Every other command has a second byte. */
    }
    else if ( KNFC_EMU_CMD_READ == cmd[0] )
    {
        answer_read(img, cmd[1], out);
        act = KNFC_EMU_ANSWER;
    }
    else if ( KNFC_EMU_CMD_READ_SIG == cmd[0] )
    {
        (void)memset(out->buf, 0, sizeof(out->buf));
        answer_buf(out, sizeof(out->buf));
        act = KNFC_EMU_ANSWER;
    }
    else if ( KNFC_EMU_CMD_READ_CNT == cmd[0] )
    {
        (void)memset(out->buf, 0, KNFC_EMU_CNT_BYTES);
        answer_buf(out, KNFC_EMU_CNT_BYTES);
        act = KNFC_EMU_ANSWER;
    }
    else if ( KNFC_EMU_CMD_HALT == cmd[0] )
    {
        act = KNFC_EMU_HALT;
    }
    else
    {
        /* Not one this tag serves. */
    }
    return act;
}
