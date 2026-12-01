/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file knfc_emu_img.h
 * @brief The bytes an emulated NFC-A card presents, built from a card request.
 */
#ifndef KNFC_EMU_IMG_H_
#define KNFC_EMU_IMG_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "knfc_emulate.h"
#include "knfc_ndef.h"
#include "kode_defs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Bytes of a Type-2 page. */
#define KNFC_EMU_PAGE_BYTES  4U
/** @brief Pages of the largest image: an NTAG215. */
#define KNFC_EMU_T2T_PAGES   135U
/** @brief Bytes of the largest image. */
#define KNFC_EMU_T2T_BYTES   (KNFC_EMU_T2T_PAGES * KNFC_EMU_PAGE_BYTES)
/** @brief Where the NDEF area starts: page 4, after the UID pages and the CC. */
#define KNFC_EMU_T2T_NDEF_OFF  16U
/** @brief Bytes of an NTAG213's NDEF area, and of an NTAG215's. */
#define KNFC_EMU_AREA_213    144U
#define KNFC_EMU_AREA_215    496U
/** @brief Bytes of a GET_VERSION answer. */
#define KNFC_EMU_VERSION_BYTES  8U
/** @brief The longest answer that is not the image's pages as they are: a
 *         READ_SIG's. */
#define KNFC_EMU_REPLY_BYTES  32U
_Static_assert((KNFC_EMU_RAW_MAX + KNFC_TLV_WRAP_LONG_BYTES) == KNFC_EMU_AREA_215,
               "the longest raw message is what an NTAG215 holds");
_Static_assert((KNFC_EMU_NDEF_MAX + KNFC_NDEF_REC_HEAD_MAX + KNFC_NDEF_PAY_HEAD_MAX)
               <= KNFC_EMU_RAW_MAX,
               "the longest text's record must fit it too");

/**
 * @brief The identity to present and the Type-2 image to serve.
 *
 * @c nfcid / @c nfcid_len / @c sens_res / @c sak are what rfalListenStart()
 * loads into passive-target memory; @c sens_res is on-the-wire order, least
 * significant byte first. @c t2t is the tag's pages, @c t2t_len bytes of them:
 * a whole NTAG213 when the message fits one, a whole NTAG215 otherwise.
 */
typedef struct {
    uint8_t  nfcid[KNFC_UID_MAX];        /**< The presented NFCID1.          */
    uint8_t  nfcid_len;                  /**< 4 or 7.                        */
    uint8_t  sens_res[2];                /**< SENS_RES, LSB first.           */
    uint8_t  sak;                        /**< SEL_RES.                       */
    uint8_t  version[KNFC_EMU_VERSION_BYTES]; /**< What GET_VERSION answers. */
    uint8_t  t2t[KNFC_EMU_T2T_BYTES];    /**< The Type-2 image.              */
    uint16_t t2t_len;                    /**< Bytes of @c t2t that are real. */
} knfc_emu_image_t;

/** @brief What to do with a reader's command. */
typedef enum {
    KNFC_EMU_NO_ANSWER = 0,  /**< Not one this tag serves.                  */
    KNFC_EMU_ANSWER,         /**< Transmit the reply.                       */
    KNFC_EMU_HALT,           /**< Sleep until the reader wakes us.          */
} knfc_emu_act_t;

/** @brief The answer to one command. @c data is into the image or into
 *         @c buf, so the struct is not copied while it is in use. */
typedef struct {
    const uint8_t *data;                       /**< What to transmit.       */
    uint16_t       len;                        /**< Bytes of @c data.       */
    bool           read;                       /**< It carries pages.       */
    uint8_t        buf[KNFC_EMU_REPLY_BYTES];  /**< An answer that is not a
                                                *   run of pages.            */
} knfc_emu_reply_t;

/**
 * @brief What an emulated tag answers to a reader's command.
 *
 * READ, FAST_READ, GET_VERSION, READ_SIG (thirty-two zeros), READ_CNT (zero)
 * and HALT. A READ goes round past the last page, a FAST_READ stops there.
 *
 * @param img The image served.
 * @param cmd The command, without its CRC.
 * @param n   How many bytes of it.
 * @param out Out: the answer. Written only on KNFC_EMU_ANSWER.
 * @return KNFC_EMU_ANSWER, KNFC_EMU_HALT, or KNFC_EMU_NO_ANSWER for a command
 *         that is none of those or is not whole.
 */
knfc_emu_act_t knfc_emu_answer(const knfc_emu_image_t *img, const uint8_t *cmd,
                               size_t n, knfc_emu_reply_t *out);

/**
 * @brief Build the presented identity and Type-2 image from @p card.
 *
 * A coherent identity (@c uid_len 4 or 7 with an @c atqa whose size bits
 * match) is presented verbatim. Otherwise a 7-byte Type-2 tag is synthesised:
 * an NXP-style UID (0x04 first, never the 0x88 cascade tag), SENS_RES 0x0044,
 * SEL_RES 0x00, and the caller's message - or a default Text record when it is
 * empty - written into the NDEF area. The UID pages and their BCC bytes are
 * always patched to the presented UID so a phone reads a consistent tag.
 *
 * @param card What to present.
 * @param out  Out: the identity and image. Written only on KODE_OK.
 * @return KODE_OK; KODE_DENIED for a NULL argument or a @c uid_len that is not
 *         0, 4 or 7; KODE_NO_RESOURCES when the message does not fit the
 *         NDEF area.
 */
kode_status_t knfc_emu_image_build(const knfc_emu_card_t *card,
                                   knfc_emu_image_t *out);

#ifdef __cplusplus
}
#endif

#endif /* KNFC_EMU_IMG_H_ */
