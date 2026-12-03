/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file knfc_ndef.h
 * @brief NDEF records: the format a phone understands, encoded and parsed.
 */
#ifndef KNFC_NDEF_H_
#define KNFC_NDEF_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kode_defs.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief The NDEF message TLV, the one this reads and writes. */
#define KNFC_TLV_NDEF        0x03U
/** @brief The terminator TLV. */
#define KNFC_TLV_TERMINATOR  0xFEU
/** @brief What knfc_ndef_wrap_tlv() adds to a message over 254 bytes: the tag,
 *         a three-byte length and the terminator. A shorter one gets two less. */
#define KNFC_TLV_WRAP_LONG_BYTES  5U

/** @brief The longest record knfc_ndef_make_uri() and _text() put around their
 *         payload: header, type length, four bytes of length, the type. */
#define KNFC_NDEF_REC_HEAD_MAX  7U
/** @brief What an English Text record's payload adds to the text: the status
 *         byte and "en". A URI record's adds one byte. */
#define KNFC_NDEF_PAY_HEAD_MAX  3U

/** @brief The TNF of a well-known type, one of the NFC Forum's: "U", "T", "Sp". */
#define KNFC_TNF_WELL_KNOWN  1U

/** @brief Which record a message turned out to carry. */
typedef enum {
    KNFC_NDEF_URI = 0,   /**< A 'U' record: a link.        */
    KNFC_NDEF_TEXT,      /**< A 'T' record: plain text.    */
} knfc_ndef_kind_t;

/** @brief What one record of a message is. */
typedef enum {
    KNFC_REC_OTHER = 0,  /**< None of the two below: its payload as it is.  */
    KNFC_REC_URI,        /**< A link.                                       */
    KNFC_REC_TEXT,       /**< A text in UTF-8.                              */
} knfc_rec_kind_t;

/** @brief One record of a message; the pointers are into the message. */
typedef struct {
    uint8_t         tnf;       /**< NDEF's TNF: what @c type is.             */
    knfc_rec_kind_t kind;      /**< What it carries.                         */
    const uint8_t  *type;      /**< Its type, not NUL-terminated.            */
    size_t          type_len;  /**< Bytes of @c type.                        */
    const char     *prefix;    /**< A link: what goes before @c data,
                                *   "https://"; "" for any other.            */
    const uint8_t  *data;      /**< A link after its prefix code, a text after
                                *   its language, any other payload whole.   */
    size_t          data_len;  /**< Bytes of @c data.                        */
} knfc_ndef_rec_t;

/**
 * @brief Encode @p uri as one NDEF URI record.
 *
 * The longest matching prefix is replaced by its one-byte code, longest
 * first: matching "https://" before "https://www." would spend four bytes to
 * say nothing.
 *
 * @param uri  The link, NUL-terminated.
 * @param out  Out: the record.
 * @param cap  How many bytes @p out holds.
 * @param used Out: how many were written.
 * @return KODE_OK, KODE_DENIED for a NULL argument, KODE_NO_RESOURCES when
 *         the record does not fit @p cap. A payload past 255 bytes makes a
 *         long record.
 */
kode_status_t knfc_ndef_make_uri(const char *uri, uint8_t *out, size_t cap,
                                 size_t *used);

/**
 * @brief Encode @p text as one NDEF Text record.
 *
 * @param text NUL-terminated, UTF-8.
 * @param lang IANA language code; NULL means "en".
 * @param out  Out: the record.
 * @param cap  How many bytes @p out holds.
 * @param used Out: how many were written.
 * @return KODE_OK, KODE_DENIED for a NULL argument or a language code past
 *         63 bytes - the status byte has six bits for it - and
 *         KODE_NO_RESOURCES when it does not fit.
 */
kode_status_t knfc_ndef_make_text(const char *text, const char *lang,
                                  uint8_t *out, size_t cap, size_t *used);

/**
 * @brief Wrap a message in an NDEF TLV with its terminator.
 *
 * @param msg     The encoded record or records.
 * @param msg_len How many bytes of it.
 * @param out     Out: TLV header, message, terminator.
 * @param cap     How many bytes @p out holds.
 * @param used    Out: how many were written.
 * @return KODE_OK, KODE_DENIED for a NULL argument, KODE_NO_RESOURCES when
 *         it does not fit or @p msg_len passes 65,534. The length takes one
 *         byte up to 254 and three from there.
 */
kode_status_t knfc_ndef_wrap_tlv(const uint8_t *msg, size_t msg_len,
                                 uint8_t *out, size_t cap, size_t *used);

/**
 * @brief Where the NDEF message is and how long it says it is, whether or not
 *        @p data holds all of it.
 *
 * What a read of a tag asks after each piece, to know how much is left. Walks
 * the TLVs from the start, stepping over lock-control and memory-control
 * TLVs, which is what a Type-2 tag puts before the message.
 *
 * @param data    The bytes read so far.
 * @param len     How many.
 * @param off     Out: where the message starts.
 * @param msg_len Out: the length its TLV declares, which may run past @p len.
 * @return KODE_OK, KODE_DENIED for a NULL argument, KODE_ERROR when @p data
 *         holds no whole header of an NDEF TLV, or an empty one, or a
 *         terminator comes before it.
 */
kode_status_t knfc_ndef_span(const uint8_t *data, size_t len, size_t *off,
                             size_t *msg_len);

/**
 * @brief Take the next record out of a message, one after another.
 *
 * @param msg The message, without its TLV.
 * @param len How many bytes of it.
 * @param pos In and out: where the record starts; 0 for the first. Moved past
 *            the record only on KODE_OK.
 * @param rec Out: the record. Written only on KODE_OK.
 * @return KODE_OK, KODE_DENIED for a NULL argument, KODE_ERROR when there are
 *         no more records or the next one is not whole.
 */
kode_status_t knfc_ndef_next(const uint8_t *msg, size_t len, size_t *pos,
                             knfc_ndef_rec_t *rec);

/**
 * @brief Read the first URI or Text record out of a bare message.
 *
 * A record that is neither is stepped over rather than refused: a tag may
 * carry several, and the one that can be shown is the answer. A UTF-16 Text
 * record is stepped over too - dumping its bytes would produce a string that
 * looks like a result and is not.
 *
 * @param msg  The message, without its TLV.
 * @param len  How many bytes of it.
 * @param out  Out: the URI or the text, NUL-terminated.
 * @param cap  How many bytes @p out holds, terminator included.
 * @param kind Out: which it was. May be NULL.
 * @return KODE_OK, KODE_DENIED for a NULL argument or a zero @p cap,
 *         KODE_NO_RESOURCES when the answer does not fit @p cap, KODE_ERROR
 *         when there is no record this can show.
 */
kode_status_t knfc_ndef_first(const uint8_t *msg, size_t len, char *out,
                              size_t cap, knfc_ndef_kind_t *kind);

/**
 * @brief Does @p s read as a link rather than as text?
 *
 * Biased towards text on purpose: writing text where a link was meant is
 * harmless, and writing a broken link makes a phone open rubbish. A known
 * prefix, or "www.", settles it; otherwise it must have no spaces and at
 * least two letters after its last dot, which is what keeps "3.14" and
 * "192.168.1.1" out.
 *
 * @param s NUL-terminated, or NULL.
 * @return true when it should be written as a URI record.
 */
bool knfc_ndef_looks_like_uri(const char *s);

#ifdef __cplusplus
}
#endif

#endif /* KNFC_NDEF_H_ */
