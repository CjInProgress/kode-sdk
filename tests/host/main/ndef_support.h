/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file ndef_support.h
 * @brief What a tag's bytes say, for the cases that make them.
 */
#ifndef NDEF_SUPPORT_H_
#define NDEF_SUPPORT_H_

#include <stddef.h>
#include <stdint.h>

#include "knfc_ndef.h"

/** @brief knfc_ndef_span(), its length no longer than what @p data holds. */
static inline kode_status_t ndef_support_find(const uint8_t *data, size_t len, size_t *off, size_t *n)
{
    kode_status_t rc = knfc_ndef_span(data, len, off, n);

    if ( (KODE_OK == rc) && (*off >= len) )
    {
        rc = KODE_ERROR;
    }
    if ( (KODE_OK == rc) && ((len - *off) < *n) )
    {
        *n = len - *off;
    }
    return rc;
}

/** @brief knfc_ndef_first() over the bytes of a tag, TLVs included. */
static inline kode_status_t ndef_support_show(const uint8_t *data, size_t len, char *out,
                                              size_t cap, knfc_ndef_kind_t *kind)
{
    size_t        off = 0U;
    size_t        n   = 0U;
    kode_status_t rc  = ndef_support_find(data, len, &off, &n);

    if ( KODE_OK == rc )
    {
        rc = knfc_ndef_first(&data[off], n, out, cap, kind);
    }
    return rc;
}

#endif /* NDEF_SUPPORT_H_ */
