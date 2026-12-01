/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file fake_app_image.c
 * @brief The head of an image in the apps region, for the requests that name one.
 */
#include <string.h>

#include "esp_image_format.h"
#include "esp_partition.h"

#include "fakes.h"
#include "kapps_fmt.h"

/** @brief The one segment the image declares, in bytes. */
#define APP_IMAGE_SEG_LEN  256U

/** @brief A flash sector. */
#define APP_IMAGE_SECTOR   4096U

void fake_app_image(uint32_t offset)
{
    const esp_partition_t * const p = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)KAPPS_PART_SUBTYPE, NULL);
    struct
    {
        esp_image_header_t         header;
        esp_image_segment_header_t seg;
    } head;

    (void)memset(&head, 0, sizeof(head));
    head.header.magic         = ESP_IMAGE_HEADER_MAGIC;
    head.header.segment_count = 1U;
    head.seg.load_addr        = 0x40000000U;
    head.seg.data_len         = APP_IMAGE_SEG_LEN;

    ESP_ERROR_CHECK(esp_partition_erase_range(p, offset, APP_IMAGE_SECTOR));
    ESP_ERROR_CHECK(esp_partition_write(p, offset, &head, sizeof(head)));
}
