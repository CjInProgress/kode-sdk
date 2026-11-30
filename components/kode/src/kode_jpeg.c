/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file kode_jpeg.c
 * @brief The standard layer's JPEG: kode_jpeg_encode() and kode_jpeg_decode().
 */
#include "kode.h"

#include "kdrv_jpeg.h"
#include "kode_entry.h"
#include "kode_sys_internal.h"
#include "sdkconfig.h"

_Static_assert(KODE_JPEG_SIDE_MAX == KDRV_JPEG_SIDE_MAX, "the longest side is the codec's");

/* Two cache lines of the least room are lost to a buffer's edges at most. */
_Static_assert(KODE_JPEG_BYTES_MIN >= (KDRV_JPEG_ROOM_MIN + (2U * KDRV_JPEG_BLOCK_ALIGN)),
               "the least room leaves the codec its own");

/** @brief kode_error()'s text when the codec's owner refuses. */
#if defined(CONFIG_KODE_JPEG)
#define JPEG_DENIED "the JPEG codec is busy"
#else
#define JPEG_DENIED "the JPEG codec is not built: set CONFIG_KODE_JPEG=y"
#endif

/** @brief kode_error()'s text when the codec's owner never answered. */
#define JPEG_SILENT "the JPEG codec did not answer"

/** @brief Its text for a file the chip does not decode. */
#define JPEG_NOT_ONE "not a JPEG the chip decodes"

/**
 * @brief Check an encode's arguments, with kode_error() saying what is wrong.
 * @param rgb565  The pixels.
 * @param w       The width.
 * @param h       The height.
 * @param quality The quality.
 * @param jpeg    The file's room.
 * @param cap     Its bytes.
 * @return true when they can be asked.
 */
static bool encode_args_ok(const uint16_t *rgb565, uint32_t w, uint32_t h, uint32_t quality, const uint8_t *jpeg,
                           size_t cap)
{
    bool ok = false;

    if ( (NULL == rgb565) || (NULL == jpeg) )
    {
        kode_err_set("kode_jpeg_encode: no buffer");
    }
    else if ( (0U == w) || (KODE_JPEG_SIDE_MAX < w) || (0U == h) || (KODE_JPEG_SIDE_MAX < h) )
    {
        kode_err_set("a picture's sides are 1 to %u pixels", (unsigned)KODE_JPEG_SIDE_MAX);
    }
    else if ( (0U == quality) || (KODE_JPEG_QUALITY_MAX < quality) )
    {
        kode_err_set("a JPEG's quality is 1 to %u", (unsigned)KODE_JPEG_QUALITY_MAX);
    }
    else if ( KODE_JPEG_BYTES_MIN > cap )
    {
        kode_err_set("a JPEG's room is at least %u bytes", (unsigned)KODE_JPEG_BYTES_MIN);
    }
    else
    {
        ok = true;
    }
    return ok;
}

/* cppcheck-suppress misra-c2012-8.7 ; a facade call: the apps outside this tree call it */
size_t kode_jpeg_encode(const uint16_t *rgb565, uint32_t w, uint32_t h, uint32_t quality, uint8_t *jpeg,
                        size_t cap)
{
    uint32_t made = 0U;

    if ( kode_enter("kode_jpeg_encode") && encode_args_ok(rgb565, w, h, quality, jpeg, cap) )
    {
        kode_status_t const rc = kode_block_jpeg_encode(rgb565, w, h, quality, jpeg, (uint32_t)cap, &made);

        switch ( rc )
        {
            case KODE_OK: {
                break;
            }
            case KODE_DENIED: {
                kode_err_set(JPEG_DENIED);
                break;
            }
            case KODE_NO_RESOURCES: {
                kode_err_set("the JPEG does not fit in %u bytes", (unsigned)cap);
                break;
            }
            case KODE_ERROR: {
                kode_err_set("the JPEG codec refused the picture");
                break;
            }
            default: {
                kode_err_set(JPEG_SILENT);
                break;
            }
        }
    }
    return made;
}

/**
 * @brief Say why a decode failed.
 * @param rc   Its status.
 * @param w    The picture's width, 0 when not known.
 * @param h    Its height, likewise.
 * @param cap  The room it had, in pixels.
 */
static void decode_err(kode_status_t rc, uint32_t w, uint32_t h, size_t cap)
{
    switch ( rc )
    {
        case KODE_DENIED: {
            kode_err_set(JPEG_DENIED);
            break;
        }
        case KODE_NO_RESOURCES: {
            if ( (w * h) > cap )
            {
                kode_err_set("the picture is %ux%u: it does not fit in %u pixels", (unsigned)w, (unsigned)h,
                             (unsigned)cap);
            }
            else
            {
                kode_err_set("out of memory");
            }
            break;
        }
        case KODE_ERROR: {
            kode_err_set(JPEG_NOT_ONE);
            break;
        }
        default: {
            kode_err_set(JPEG_SILENT);
            break;
        }
    }
}

/* cppcheck-suppress misra-c2012-8.7 ; a facade call: the apps outside this tree call it */
bool kode_jpeg_decode(const uint8_t *jpeg, size_t len, uint16_t *rgb565, size_t cap, uint32_t *w,
                      uint32_t *h)
{
    uint16_t wide = 0U;
    uint16_t high = 0U;
    bool     done = false;

    if ( kode_enter("kode_jpeg_decode") )
    {
        if ( (NULL == jpeg) || ((NULL == rgb565) && (0U != cap)) )
        {
            kode_err_set("kode_jpeg_decode: no buffer");
        }
        else if ( 0U == len )
        {
            kode_err_set(JPEG_NOT_ONE);
        }
        else
        {
            kode_status_t const rc = kode_block_jpeg_decode(jpeg, (uint32_t)len, rgb565, (uint32_t)cap, &wide,
                                                            &high);

            done = (KODE_OK == rc);
            if ( !done )
            {
                decode_err(rc, wide, high, cap);
            }
        }
    }
    if ( NULL != w )
    {
        *w = wide;
    }
    if ( NULL != h )
    {
        *h = high;
    }
    return done;
}
