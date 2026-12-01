/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file kdrv_c5img.h
 * @brief What an image would do to the C5 it is written into.
 *
 * An image goes into the C5 over the link, and the link is the only way back
 * to it: one that does not boot leaves the C5 out of reach for good. Two kinds
 * do not boot and pass every check the C5 makes: one built closed, on an open
 * C5, and one that reads its partition table from another place. The first
 * bytes of the image say both (kode_mark_t), and this reads them. Pure C.
 */
#ifndef KDRV_C5IMG_H_
#define KDRV_C5IMG_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KDRV_C5IMG_TABLE_OFF  0x10000U /**< Where every Kode Dot's C5 has its partition table. */
#define KDRV_C5IMG_PROBE_LEN  304U     /**< Bytes of the image kdrv_c5img_probe() makes. */
#define KDRV_C5IMG_ASKS       3U       /**< Refusals of it in a row that make a C5 closed. */

/** @brief Which C5 an image is for. */
typedef enum {
    KDRV_C5IMG_ANY = 0,  /**< Built open: an open C5 boots it, a closed one refuses it. */
    KDRV_C5IMG_CLOSED,   /**< Built closed: an open C5 takes it and never boots again.  */
    KDRV_C5IMG_TABLE,    /**< Its partition table is elsewhere: no C5 boots it.         */
    KDRV_C5IMG_NO_MARK,  /**< It does not say: nothing here knows whether it boots.     */
} kdrv_c5img_t;

/** @brief What the C5 made of the probe. */
typedef enum {
    KDRV_C5IMG_REFUSED = 0, /**< Not valid to it, for a signature or for anything else. */
    KDRV_C5IMG_TAKEN,       /**< Valid to it: this C5 asks for no signature.            */
    KDRV_C5IMG_SILENT,      /**< It did not say.                                        */
} kdrv_c5img_says_t;

/**
 * @brief Send the C5 the probe, in an OTA session of its own.
 * @param probe KDRV_C5IMG_PROBE_LEN bytes.
 * @return What the C5 made of it.
 */
typedef kdrv_c5img_says_t (*kdrv_c5img_ask_t)(const uint8_t *probe);

/**
 * @brief Read from a whole image which C5 it is for.
 *
 * @param img The image.
 * @param len Its length in bytes, signature included.
 * @return Which C5 it is for.
 */
kdrv_c5img_t kdrv_c5img_judge(const uint8_t *img, uint32_t len);

/**
 * @brief Make of an image a small one, whole and unsigned, with its name.
 *
 * Only an open C5 takes it at the end of an OTA session, so it tells one from
 * the other. It is never activated.
 *
 * @param img The image it is made of.
 * @param len Its length in bytes.
 * @param out KDRV_C5IMG_PROBE_LEN bytes.
 * @return false when @p img is no image, or too short to carry IDF's
 *         descriptor; @p out is then not to be used.
 */
bool kdrv_c5img_probe(const uint8_t *img, uint32_t len, uint8_t *out);

/**
 * @brief Ask the C5 whether it is closed.
 *
 * The C5 gives one refusal for every way a verification fails, a moment with
 * no memory among them, so only KDRV_C5IMG_ASKS of them in a row, each in its
 * own session, are a closed C5. Taking the probe once is an open one.
 *
 * @param ask   What sends the probe; called KDRV_C5IMG_ASKS times at most, and
 *              no more once the C5 took it or did not say.
 * @param probe What kdrv_c5img_probe() made.
 * @return KDRV_C5IMG_REFUSED of a closed C5, KDRV_C5IMG_TAKEN of an open one,
 *         and KDRV_C5IMG_SILENT when it cannot be told.
 */
kdrv_c5img_says_t kdrv_c5img_ask(kdrv_c5img_ask_t ask, const uint8_t *probe);

#ifdef __cplusplus
}
#endif

#endif /* KDRV_C5IMG_H_ */
