/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_kdrv_c5img.c
 * @brief What an image would do to the C5 it is written into, read from its bytes.
 */
#include <stdio.h>
#include <string.h>

#include "unity.h"

#include "esp_app_desc.h"   /* to lay IDF's own descriptor in an image */
#include "kapp_desc.h"
#include "kdrv_c5img.h"
#include "kode_wire.h"

/** @brief An image as long as a closed build is at least: padded to 64 KB, and its signature. */
#define IMG_PADDED  0x10000U
#define IMG_SIGNED  (IMG_PADDED + 0x1000U)
#define IMG_PLAIN   0x8010U     /**< An open build is padded to 16 bytes only. */
#define SEG_LOAD    0x42100020U /**< Where the C5 maps an image's first segment. */

static uint8_t s_img[IMG_SIGNED];

/** @brief An image of @p project at @p version, with no mark. */
static void put_image(const char *project, const char *version)
{
    esp_app_desc_t d;
    static const uint8_t SEG[4] = { 0x20U, 0x00U, 0x10U, 0x42U };

    (void)memset(s_img, 0, sizeof(s_img));
    s_img[0]  = KAPP_IMAGE_MAGIC;
    s_img[1]  = 6U;                    /* segments */
    s_img[2]  = 2U;                    /* flash mode */
    s_img[KAPP_IMAGE_CHIP_OFF] = 23U;  /* the ESP32-C5 */
    s_img[23] = 1U;                    /* a hash is appended */
    (void)memcpy(&s_img[24], SEG, sizeof(SEG));
    s_img[29] = 0x25U;                 /* a first segment of some KB */

    (void)memset(&d, 0, sizeof(d));
    d.magic_word = ESP_APP_DESC_MAGIC_WORD;
    (void)snprintf(d.project_name, sizeof(d.project_name), "%s", project);
    (void)snprintf(d.version, sizeof(d.version), "%s", version);
    (void)memcpy(&s_img[32], &d, sizeof(d));
}

/** @brief Give the image its mark. */
static void put_mark(uint8_t flags, uint32_t table_off)
{
    kode_mark_t m;

    (void)memset(&m, 0, sizeof(m));
    m.magic     = KODE_MARK_MAGIC;
    m.version   = KODE_MARK_VERSION;
    m.flags     = flags;
    m.table_off = table_off;
    (void)memcpy(&s_img[KODE_MARK_OFF], &m, sizeof(m));
}

/** @brief Append a Secure Boot v2 signature sector to the padded image. */
static void put_signature(void)
{
    s_img[IMG_PADDED]      = 0xE7U;
    s_img[IMG_PADDED + 1U] = 0x02U;
}

TEST_CASE("a marked open image is for any C5", "[c5img]")
{
    put_image("kode_c5", "0.1.4");
    put_mark(0U, 0x10000U);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_ANY, kdrv_c5img_judge(s_img, IMG_PLAIN));
}

TEST_CASE("a marked closed image is for a closed C5, signed or not", "[c5img]")
{
    put_image("kode_c5", "0.1.4");
    put_mark(KODE_MARK_F_CLOSED, 0x10000U);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_CLOSED, kdrv_c5img_judge(s_img, IMG_PADDED));
    put_signature();
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_CLOSED, kdrv_c5img_judge(s_img, IMG_SIGNED));
}

TEST_CASE("an image that reads its partition table elsewhere is for no C5", "[c5img]")
{
    put_image("kode_c5", "0.1.4");
    put_mark(0U, 0x8000U);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_TABLE, kdrv_c5img_judge(s_img, IMG_PLAIN));
    put_mark(KODE_MARK_F_CLOSED, 0x8000U);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_TABLE, kdrv_c5img_judge(s_img, IMG_PADDED));
}

TEST_CASE("the mark is read in an image of any name", "[c5img]")
{
    put_image("mine", "1");
    put_mark(0U, 0x10000U);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_ANY, kdrv_c5img_judge(s_img, IMG_PLAIN));
}

TEST_CASE("a later mark keeps these fields where they are", "[c5img]")
{
    put_image("kode_c5", "0.2.0");
    put_mark(KODE_MARK_F_CLOSED, 0x10000U);
    s_img[KODE_MARK_OFF + offsetof(kode_mark_t, version)] = KODE_MARK_VERSION + 1U;
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_CLOSED, kdrv_c5img_judge(s_img, IMG_PADDED));
    s_img[KODE_MARK_OFF + offsetof(kode_mark_t, version)] = 0U;
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK, kdrv_c5img_judge(s_img, IMG_PADDED));
}

TEST_CASE("an image with no mark says nothing of itself", "[c5img]")
{
    put_image("kode_c5", "0.1.2");
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK, kdrv_c5img_judge(s_img, IMG_PLAIN));
    put_image("kode_c5", "0.1.4");
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK, kdrv_c5img_judge(s_img, IMG_PLAIN));
    put_image("network_adapter", "0.1.3");
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK, kdrv_c5img_judge(s_img, IMG_PLAIN));
}

TEST_CASE("a release from before the mark says nothing of itself, signed or not", "[c5img]")
{
    put_image("kode_c5", "0.1.3");
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK, kdrv_c5img_judge(s_img, IMG_PLAIN));
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK, kdrv_c5img_judge(s_img, IMG_PADDED));
    put_signature();
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK, kdrv_c5img_judge(s_img, IMG_SIGNED));
}

TEST_CASE("what is too short for a mark has none", "[c5img]")
{
    put_image("kode_c5", "0.1.4");
    put_mark(0U, 0x10000U);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK,
                          kdrv_c5img_judge(s_img, KODE_MARK_OFF + sizeof(kode_mark_t) - 1U));
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_ANY,
                          kdrv_c5img_judge(s_img, KODE_MARK_OFF + sizeof(kode_mark_t)));
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK, kdrv_c5img_judge(s_img, 0U));
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_NO_MARK, kdrv_c5img_judge(NULL, IMG_PLAIN));
}

TEST_CASE("the probe is a whole image of one segment that nobody signed", "[c5img]")
{
    uint8_t probe[KDRV_C5IMG_PROBE_LEN];
    uint8_t sum = 0xEFU;

    put_image("kode_c5", "0.1.4");
    put_mark(KODE_MARK_F_CLOSED, 0x10000U);
    (void)memset(probe, 0xA5, sizeof(probe));
    TEST_ASSERT_TRUE(kdrv_c5img_probe(s_img, IMG_SIGNED, probe));

    /* The header is the image's, but for the segments and the hash. */
    TEST_ASSERT_EQUAL_UINT8(KAPP_IMAGE_MAGIC, probe[0]);
    TEST_ASSERT_EQUAL_UINT8(1U, probe[1]);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(&s_img[2], &probe[2], 21U);
    TEST_ASSERT_EQUAL_UINT8(0U, probe[23]);
    /* One segment: where the image's first one goes, the descriptor long. */
    TEST_ASSERT_EQUAL_UINT8_ARRAY(&s_img[24], &probe[24], 4U);
    TEST_ASSERT_EQUAL_UINT8(0x00U, probe[28]);
    TEST_ASSERT_EQUAL_UINT8(0x01U, probe[29]);
    TEST_ASSERT_EQUAL_UINT8(0x00U, probe[30]);
    TEST_ASSERT_EQUAL_UINT8(0x00U, probe[31]);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(&s_img[32], &probe[32], 256U);
    /* Zeros to the next sixteen bytes, the last one the checksum. */
    for ( size_t i = 288U; 303U > i; ++i )
    {
        TEST_ASSERT_EQUAL_UINT8(0U, probe[i]);
    }
    for ( size_t i = 32U; 288U > i; ++i )
    {
        sum ^= probe[i];
    }
    TEST_ASSERT_EQUAL_UINT8(sum, probe[303]);
}

TEST_CASE("there is no probe of what is not an image", "[c5img]")
{
    uint8_t probe[KDRV_C5IMG_PROBE_LEN];

    put_image("kode_c5", "0.1.4");
    TEST_ASSERT_FALSE(kdrv_c5img_probe(s_img, 287U, probe));
    TEST_ASSERT_TRUE(kdrv_c5img_probe(s_img, 288U, probe));
    s_img[0] = 0U;
    TEST_ASSERT_FALSE(kdrv_c5img_probe(s_img, IMG_PLAIN, probe));
    TEST_ASSERT_FALSE(kdrv_c5img_probe(NULL, IMG_PLAIN, probe));
}

/** @brief What the C5 says to each probe, in order, and how many it was sent. */
static kdrv_c5img_says_t s_says[KDRV_C5IMG_ASKS + 1U];
static uint32_t          s_asked;
static const uint8_t    *s_probe;

/** @brief Give the C5's answers. */
static void c5_says(kdrv_c5img_says_t a, kdrv_c5img_says_t b, kdrv_c5img_says_t c)
{
    s_says[0] = a;
    s_says[1] = b;
    s_says[2] = c;
    s_says[3] = KDRV_C5IMG_SILENT;
    s_asked   = 0U;
    s_probe   = NULL;
}

static kdrv_c5img_says_t c5_asked(const uint8_t *probe)
{
    TEST_ASSERT_LESS_THAN_UINT32(KDRV_C5IMG_ASKS, s_asked);
    s_probe = probe;
    return s_says[s_asked++];
}

TEST_CASE("a C5 that refuses the probe every time is closed", "[c5img]")
{
    const uint8_t probe[KDRV_C5IMG_PROBE_LEN] = { 0U };

    c5_says(KDRV_C5IMG_REFUSED, KDRV_C5IMG_REFUSED, KDRV_C5IMG_REFUSED);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_REFUSED, kdrv_c5img_ask(&c5_asked, probe));
    TEST_ASSERT_EQUAL_UINT32(3U, s_asked);
    TEST_ASSERT_EQUAL_PTR(probe, s_probe);
}

TEST_CASE("a C5 that takes the probe once is open, whatever it said before", "[c5img]")
{
    const uint8_t probe[KDRV_C5IMG_PROBE_LEN] = { 0U };

    c5_says(KDRV_C5IMG_TAKEN, KDRV_C5IMG_REFUSED, KDRV_C5IMG_REFUSED);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_TAKEN, kdrv_c5img_ask(&c5_asked, probe));
    TEST_ASSERT_EQUAL_UINT32(1U, s_asked);
    c5_says(KDRV_C5IMG_REFUSED, KDRV_C5IMG_TAKEN, KDRV_C5IMG_REFUSED);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_TAKEN, kdrv_c5img_ask(&c5_asked, probe));
    TEST_ASSERT_EQUAL_UINT32(2U, s_asked);
    c5_says(KDRV_C5IMG_REFUSED, KDRV_C5IMG_REFUSED, KDRV_C5IMG_TAKEN);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_TAKEN, kdrv_c5img_ask(&c5_asked, probe));
    TEST_ASSERT_EQUAL_UINT32(3U, s_asked);
}

TEST_CASE("a C5 that does not answer is neither open nor closed", "[c5img]")
{
    const uint8_t probe[KDRV_C5IMG_PROBE_LEN] = { 0U };

    c5_says(KDRV_C5IMG_SILENT, KDRV_C5IMG_REFUSED, KDRV_C5IMG_REFUSED);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_SILENT, kdrv_c5img_ask(&c5_asked, probe));
    TEST_ASSERT_EQUAL_UINT32(1U, s_asked);
    c5_says(KDRV_C5IMG_REFUSED, KDRV_C5IMG_REFUSED, KDRV_C5IMG_SILENT);
    TEST_ASSERT_EQUAL_INT(KDRV_C5IMG_SILENT, kdrv_c5img_ask(&c5_asked, probe));
    TEST_ASSERT_EQUAL_UINT32(3U, s_asked);
}
