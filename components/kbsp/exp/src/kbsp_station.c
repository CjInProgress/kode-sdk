/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file kbsp_station.c
 * @brief The camera module's four pin maps, as J3 IO numbers.
 */
#include "kbsp_station.h"

const kbsp_cam_map_t KBSP_CAM_MAPS[] = {
    [KBSP_CAM_MAP_V10_UPRIGHT] = {
        .scl = 8U, .sda = 9U, .pwdn = 11U, .vsync = 10U, .href = 12U, .pclk = 19U,
        .d = { 17U, 15U, 16U, 18U, 20U, 21U, 14U, 13U },
    },
    [KBSP_CAM_MAP_V10_TURNED] = {
        .scl = 16U, .sda = 15U, .pwdn = 17U, .vsync = 18U, .href = 20U, .pclk = 13U,
        .d = { 11U, 9U, 8U, 10U, 12U, 14U, 21U, 19U },
    },
    [KBSP_CAM_MAP_V11_UPRIGHT] = {
        .scl = 8U, .sda = 9U, .pwdn = 15U, .vsync = 16U, .href = 18U, .pclk = 21U,
        .d = { 13U, 11U, 10U, 12U, 14U, 19U, 20U, 17U },
    },
    [KBSP_CAM_MAP_V11_TURNED] = {
        .scl = 16U, .sda = 15U, .pwdn = 9U, .vsync = 8U, .href = 10U, .pclk = 14U,
        .d = { 19U, 17U, 18U, 20U, 21U, 13U, 12U, 11U },
    },
};

_Static_assert((sizeof(KBSP_CAM_MAPS) / sizeof(KBSP_CAM_MAPS[0])) == KBSP_CAM_MAP_COUNT,
               "one map per version and side");
