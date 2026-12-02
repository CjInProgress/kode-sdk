/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file test_kode_region.c
 * @brief The kodeOS that was started as an app gives the board back.
 */
#include <setjmp.h>

#include "unity.h"

#include "Mockkdrv_slot.h"

#include "fakes.h"
#include "kode_region.h"

TEST_CASE("a kodeOS that runs from the apps region resets by the watchdog",
          "[kode_region]")
{
    unsigned const hard = fake_system_hard_restarts();
    unsigned const soft = fake_system_restarts();

    Mockkdrv_slot_Init();
    kdrv_running_in_apps_ExpectAndReturn(true);
    if ( setjmp(*fake_system_arm_restart()) == 0 )
    {
        kode_region_gate();
    }
    Mockkdrv_slot_Verify();
    Mockkdrv_slot_Destroy();

    /* esp_restart() keeps a sticky request and would start the same image. */
    TEST_ASSERT_EQUAL_UINT(soft, fake_system_restarts());
    TEST_ASSERT_EQUAL_UINT(hard + 1U, fake_system_hard_restarts());
}

TEST_CASE("a kodeOS in its slot goes on", "[kode_region]")
{
    unsigned const hard = fake_system_hard_restarts();

    Mockkdrv_slot_Init();
    kdrv_running_in_apps_ExpectAndReturn(false);
    kode_region_gate();
    Mockkdrv_slot_Verify();
    Mockkdrv_slot_Destroy();

    TEST_ASSERT_EQUAL_UINT(hard, fake_system_hard_restarts());
}
