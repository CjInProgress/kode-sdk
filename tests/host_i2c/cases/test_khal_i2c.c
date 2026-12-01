/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_khal_i2c.c
 * @brief The board's bus: one transfer at a time, and none that ends with another one's completion.
 *
 * The seam is the real source and keeps its state in statics, so the cases
 * run in the order they are written: the bus that will not come up first, then
 * the one that does, and the rest on it.
 */
#include <stdint.h>

#include "unity.h"

#include "driver/i2c_master.h"
#include "fakes.h"
#include "hal/i2c_ll.h"
#include "kbsp_board.h"
#include "khal_i2c.h"

#define ASK_MS  100U   /**< How long an answer is waited for. */

static khal_i2c_dev_t s_here;    /**< The device that answers.          */
static khal_i2c_dev_t s_empty;   /**< One at an address nobody holds.   */

TEST_CASE("with no bus nobody answers and no device is taken", "[khal_i2c]")
{
    khal_i2c_dev_t dev = NULL;

    TEST_ASSERT_FALSE(khal_i2c_probe(FAKE_HERE, ASK_MS));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, khal_i2c_add(FAKE_HERE, &dev));
    TEST_ASSERT_EQUAL_UINT32(0U, g_xfers);
}

TEST_CASE("a bus that will not come up, whole or in part, leaves nothing behind", "[khal_i2c]")
{
    g_refuse_bus = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, khal_i2c_init());
    TEST_ASSERT_NULL(khal_i2c_bus());
    TEST_ASSERT_EQUAL_UINT32(0U, g_buses);

    g_refuse_bus = false;
    g_refuse_dev = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, khal_i2c_init());
    TEST_ASSERT_EQUAL_UINT32(0U, g_buses);
    TEST_ASSERT_FALSE(khal_i2c_probe(FAKE_HERE, ASK_MS));
}

TEST_CASE("the bus comes up once", "[khal_i2c]")
{
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_init());
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_init());
    TEST_ASSERT_NOT_NULL(khal_i2c_bus());
    TEST_ASSERT_EQUAL_UINT32(1U, g_buses);
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_add(FAKE_HERE, &s_here));
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_add(FAKE_EMPTY, &s_empty));
}

TEST_CASE("a probe answers for the device that is there and for no other, time after time",
          "[khal_i2c]")
{
    for ( uint32_t i = 0U; 4U > i; ++i )
    {
        TEST_ASSERT_FALSE(khal_i2c_probe(FAKE_EMPTY, ASK_MS));
        TEST_ASSERT_TRUE(khal_i2c_probe(FAKE_HERE, ASK_MS));
    }
    /* Once each: an address is not asked twice. */
    TEST_ASSERT_EQUAL_UINT32(8U, g_xfers);
}

TEST_CASE("a probe past the 7-bit addresses never reaches the driver", "[khal_i2c]")
{
    TEST_ASSERT_FALSE(khal_i2c_probe(0x80U, ASK_MS));
    TEST_ASSERT_EQUAL_UINT32(0U, g_addr_asked);
    TEST_ASSERT_EQUAL_UINT32(0U, g_xfers);
}

TEST_CASE("after a probe nobody answered, a read reads the chip", "[khal_i2c]")
{
    uint8_t v[2] = { 0xEEU, 0xEEU };

    TEST_ASSERT_FALSE(khal_i2c_probe(FAKE_EMPTY, ASK_MS));
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_read_reg(s_here, 0x14U, v, sizeof(v)));
    TEST_ASSERT_EQUAL_HEX8(FAKE_VALUE, v[0]);
    TEST_ASSERT_EQUAL_HEX8(FAKE_VALUE, v[1]);
}

TEST_CASE("after a read, a write or a burst nobody answered, a read reads the chip", "[khal_i2c]")
{
    uint8_t const out[3] = { 1U, 2U, 3U };
    uint8_t       v      = 0xEEU;

    TEST_ASSERT_EQUAL_INT(KODE_ERROR, khal_i2c_read_reg(s_empty, 0U, &v, 1U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_read_reg(s_here, 0x14U, &v, 1U));
    TEST_ASSERT_EQUAL_HEX8(FAKE_VALUE, v);

    v = 0xEEU;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, khal_i2c_write_reg(s_empty, 0U, 1U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_read_reg(s_here, 0x14U, &v, 1U));
    TEST_ASSERT_EQUAL_HEX8(FAKE_VALUE, v);

    v = 0xEEU;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, khal_i2c_write_regs(s_empty, 0U, out, sizeof(out)));
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_read_reg(s_here, 0x14U, &v, 1U));
    TEST_ASSERT_EQUAL_HEX8(FAKE_VALUE, v);
}

TEST_CASE("a transfer that went through drops nothing", "[khal_i2c]")
{
    uint8_t const out[3] = { 1U, 2U, 3U };
    uint8_t       v      = 0U;

    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_write_reg(s_here, 0U, 1U));
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_write_regs(s_here, 0U, out, sizeof(out)));
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_read_reg(s_here, 0U, &v, 1U));
    TEST_ASSERT_TRUE(khal_i2c_probe(FAKE_HERE, ASK_MS));
    TEST_ASSERT_EQUAL_UINT32(0U, g_dropped);
}

TEST_CASE("a burst of a bad length is refused before the bus is taken", "[khal_i2c]")
{
    uint8_t const out[1] = { 1U };

    TEST_ASSERT_EQUAL_INT(KODE_DENIED, khal_i2c_write_regs(s_here, 0U, NULL, 1U));
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, khal_i2c_write_regs(s_here, 0U, out, 0U));
    TEST_ASSERT_EQUAL_INT(KODE_DENIED, khal_i2c_write_regs(s_here, 0U, out, KHAL_I2C_BURST_MAX + 1U));
    TEST_ASSERT_EQUAL_UINT32(0U, g_xfers);
}

TEST_CASE("a probe and a read the driver refuses say so and give the bus back", "[khal_i2c]")
{
    uint8_t v = 0U;

    g_stuck = true;
    TEST_ASSERT_FALSE(khal_i2c_probe(FAKE_HERE, ASK_MS));
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, khal_i2c_read_reg(s_here, 0U, &v, 1U));
    TEST_ASSERT_EQUAL_INT32(0, g_lock_depth);
}

TEST_CASE("a driver with its own bus asks through its device and is told why not", "[khal_i2c]")
{
    uint32_t const ctrl = 1U;
    uint32_t const was  = g_i2c_hw[ctrl].cleared;

    /* Nobody else is on that bus: its own driver sees to that, so none is held here. */
    TEST_ASSERT_EQUAL_INT(KODE_OK, khal_i2c_ask(s_here, ctrl, ASK_MS));
    TEST_ASSERT_EQUAL_UINT32(was, g_i2c_hw[ctrl].cleared);
    TEST_ASSERT_EQUAL_INT(KODE_IO_ERROR, khal_i2c_ask(s_empty, ctrl, ASK_MS));
    TEST_ASSERT_EQUAL_UINT32(was + 1U, g_i2c_hw[ctrl].cleared);
    g_stuck = true;
    TEST_ASSERT_EQUAL_INT(KODE_ERROR, khal_i2c_ask(s_here, ctrl, ASK_MS));
    TEST_ASSERT_EQUAL_UINT32(was + 2U, g_i2c_hw[ctrl].cleared);
    g_viol_lock = 0U;
}

TEST_CASE("nothing is dropped on a controller the chip does not have", "[khal_i2c]")
{
    khal_i2c_drop_pending(2U);
    khal_i2c_drop_pending(UINT32_MAX);
    TEST_ASSERT_EQUAL_UINT32(0U, g_dropped);
}
