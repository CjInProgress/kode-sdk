/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file kdrv_c5img.c
 * @brief What an image would do to the C5 it is written into (kdrv_c5img.h).
 */
#include <stddef.h>
#include <string.h>

#include "kapp_desc.h"
#include "kdrv_c5img.h"
#include "kode_wire.h"

/* The small image, laid out as the bootloader reads any other. */
#define C5IMG_SEGS_OFF    1U         /**< The header's count of segments.                  */
#define C5IMG_HASHED_OFF  23U        /**< The header's word on a hash after the image.     */
#define C5IMG_SEG_LEN     4U         /**< Bytes of a segment's length, after its address.  */
#define C5IMG_SEG_OFF     (KAPP_IMAGE_HDR_LEN + 4U)  /**< The first segment's length.      */
#define C5IMG_DATA_OFF    (C5IMG_SEG_OFF + C5IMG_SEG_LEN) /**< The first segment's bytes.  */
#define C5IMG_DATA_LEN    256U       /**< IDF's descriptor, whole.                         */
#define C5IMG_DATA_END    (C5IMG_DATA_OFF + C5IMG_DATA_LEN) /**< One past them.            */
#define C5IMG_SUM_SEED    0xEFU      /**< What an image's checksum starts from.            */

_Static_assert(KDRV_C5IMG_PROBE_LEN == (C5IMG_DATA_END + 16U),
               "the probe is padded to the next 16 bytes, the last one its checksum");

kdrv_c5img_t kdrv_c5img_judge(const uint8_t *img, uint32_t len)
{
    kdrv_c5img_t which = KDRV_C5IMG_NO_MARK;
    kode_mark_t  mark;

    if ( (NULL != img) && ((KODE_MARK_OFF + sizeof(mark)) <= len) )
    {
        /* cppcheck-suppress misra-c2012-21.15 ; the image is bytes; kode_mark_t is packed and its size asserted */
        (void)memcpy(&mark, &img[KODE_MARK_OFF], sizeof(mark));
        /* A later mark adds fields after these, never before. */
        if ( (KODE_MARK_MAGIC != mark.magic) || (KODE_MARK_VERSION > mark.version) )
        {
            which = KDRV_C5IMG_NO_MARK;
        }
        else if ( KDRV_C5IMG_TABLE_OFF != mark.table_off )
        {
            which = KDRV_C5IMG_TABLE;
        }
        else if ( 0U != (mark.flags & KODE_MARK_F_CLOSED) )
        {
            which = KDRV_C5IMG_CLOSED;
        }
        else
        {
            which = KDRV_C5IMG_ANY;
        }
    }
    return which;
}

bool kdrv_c5img_probe(const uint8_t *img, uint32_t len, uint8_t *out)
{
    uint16_t chip = 0U;
    bool     is   = false;

    if ( (NULL != img) && (C5IMG_DATA_END <= len)
        && (kapp_image_chip(img, (size_t)len, &chip) == KODE_OK) )
    {
        uint8_t sum = C5IMG_SUM_SEED;

        (void)memset(out, 0, KDRV_C5IMG_PROBE_LEN);
        (void)memcpy(out, img, C5IMG_DATA_END);
        out[C5IMG_SEGS_OFF]     = 1U;
        out[C5IMG_HASHED_OFF]   = 0U;
        out[C5IMG_SEG_OFF]      = (uint8_t)(C5IMG_DATA_LEN & 0xFFU);
        out[C5IMG_SEG_OFF + 1U] = (uint8_t)(C5IMG_DATA_LEN >> 8U);
        out[C5IMG_SEG_OFF + 2U] = 0U;
        out[C5IMG_SEG_OFF + 3U] = 0U;
        for ( size_t i = C5IMG_DATA_OFF; C5IMG_DATA_END > i; ++i )
        {
            sum ^= out[i];
        }
        out[KDRV_C5IMG_PROBE_LEN - 1U] = sum;
        is = true;
    }
    return is;
}

kdrv_c5img_says_t kdrv_c5img_ask(kdrv_c5img_ask_t ask, const uint8_t *probe)
{
    kdrv_c5img_says_t says = KDRV_C5IMG_REFUSED;

    for ( uint32_t i = 0U; (KDRV_C5IMG_ASKS > i) && (KDRV_C5IMG_REFUSED == says); ++i )
    {
        says = ask(probe);
    }
    return says;
}
