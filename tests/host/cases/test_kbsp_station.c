/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_kbsp_station.c
 * @brief The E5 station's facts: the camera module's four pin maps on J3.
 */
#include <stdbool.h>
#include <stdint.h>

#include "unity.h"

#include "kbsp_exp.h"
#include "kbsp_pins.h"
#include "kbsp_station.h"

/** @brief J3's pins in the header's own order, the one a turned module mirrors. */
static const uint8_t HEADER_ORDER[KBSP_EXP_COUNT] = {
    KBSP_PIN_EXP_1,  KBSP_PIN_EXP_2,  KBSP_PIN_EXP_3,  KBSP_PIN_EXP_4,  KBSP_PIN_EXP_5,
    KBSP_PIN_EXP_6,  KBSP_PIN_EXP_7,  KBSP_PIN_EXP_8,  KBSP_PIN_EXP_9,  KBSP_PIN_EXP_10,
    KBSP_PIN_EXP_11, KBSP_PIN_EXP_12, KBSP_PIN_EXP_13, KBSP_PIN_EXP_14,
};

/** @brief Where pin @p io sits in HEADER_ORDER, counted from 0. */
static uint32_t place_of(uint8_t io)
{
    uint32_t i = 0U;

    while ( (KBSP_EXP_COUNT > i) && (HEADER_ORDER[i] != io) )
    {
        i++;
    }
    TEST_ASSERT_TRUE_MESSAGE(KBSP_EXP_COUNT > i, "a map names a pin the header does not have");
    return i;
}

/** @brief The fourteen lines of @p m, in the order the struct names them. */
static void lines_of(const kbsp_cam_map_t *m, uint8_t out[KBSP_CAM_LINES])
{
    out[0] = m->scl;
    out[1] = m->sda;
    out[2] = m->pwdn;
    out[3] = m->vsync;
    out[4] = m->href;
    out[5] = m->pclk;
    for ( uint32_t i = 0U; KBSP_CAM_DATA_LINES > i; ++i )
    {
        out[6U + i] = m->d[i];
    }
}

TEST_CASE("each camera map takes J3's fourteen pins once each", "[kbsp_station]")
{
    TEST_ASSERT_EQUAL_UINT32(KBSP_EXP_COUNT, KBSP_CAM_LINES);

    for ( uint32_t m = 0U; KBSP_CAM_MAP_COUNT > m; ++m )
    {
        uint8_t lines[KBSP_CAM_LINES];
        bool    seen[KBSP_EXP_IO_LAST + 1U] = { false };

        lines_of(&KBSP_CAM_MAPS[m], lines);
        for ( uint32_t i = 0U; KBSP_CAM_LINES > i; ++i )
        {
            TEST_ASSERT_TRUE(KBSP_EXP_IO_FIRST <= lines[i]);
            TEST_ASSERT_TRUE(KBSP_EXP_IO_LAST >= lines[i]);
            TEST_ASSERT_FALSE_MESSAGE(seen[lines[i]], "a map names a pin twice");
            seen[lines[i]] = true;
        }
    }
}

TEST_CASE("a version's turned map is its upright map turned half round", "[kbsp_station]")
{
    static const uint32_t pairs[][2] = {
        { KBSP_CAM_MAP_V10_UPRIGHT, KBSP_CAM_MAP_V10_TURNED },
        { KBSP_CAM_MAP_V11_UPRIGHT, KBSP_CAM_MAP_V11_TURNED },
    };

    for ( uint32_t p = 0U; (sizeof(pairs) / sizeof(pairs[0])) > p; ++p )
    {
        uint8_t up[KBSP_CAM_LINES];
        uint8_t turned[KBSP_CAM_LINES];

        lines_of(&KBSP_CAM_MAPS[pairs[p][0]], up);
        lines_of(&KBSP_CAM_MAPS[pairs[p][1]], turned);
        for ( uint32_t i = 0U; KBSP_CAM_LINES > i; ++i )
        {
            TEST_ASSERT_EQUAL_UINT32((KBSP_EXP_COUNT - 1U) - place_of(up[i]), place_of(turned[i]));
        }
    }
}

TEST_CASE("the upright maps share one I2C pair, GPIO8/9, and the turned ones GPIO16/15",
          "[kbsp_station]")
{
    static const uint32_t upright[] = { KBSP_CAM_MAP_V10_UPRIGHT, KBSP_CAM_MAP_V11_UPRIGHT };
    static const uint32_t turned[]  = { KBSP_CAM_MAP_V10_TURNED, KBSP_CAM_MAP_V11_TURNED };

    for ( uint32_t i = 0U; KBSP_CAM_VERSIONS > i; ++i )
    {
        const kbsp_cam_map_t *const u = &KBSP_CAM_MAPS[upright[i]];
        const kbsp_cam_map_t *const t = &KBSP_CAM_MAPS[turned[i]];

        TEST_ASSERT_EQUAL_UINT8(KBSP_PIN_EXP_1, u->scl);
        TEST_ASSERT_EQUAL_UINT8(KBSP_PIN_EXP_2, u->sda);
        TEST_ASSERT_EQUAL_UINT8(KBSP_PIN_EXP_14, t->scl);
        TEST_ASSERT_EQUAL_UINT8(KBSP_PIN_EXP_13, t->sda);
    }
}

TEST_CASE("the two versions differ in where PWDN sits", "[kbsp_station]")
{
    TEST_ASSERT_NOT_EQUAL(KBSP_CAM_MAPS[KBSP_CAM_MAP_V10_UPRIGHT].pwdn,
                          KBSP_CAM_MAPS[KBSP_CAM_MAP_V11_UPRIGHT].pwdn);
    TEST_ASSERT_NOT_EQUAL(KBSP_CAM_MAPS[KBSP_CAM_MAP_V10_TURNED].pwdn,
                          KBSP_CAM_MAPS[KBSP_CAM_MAP_V11_TURNED].pwdn);
}
