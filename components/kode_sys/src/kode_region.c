/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file kode_region.c
 * @brief The kodeOS that was started as an app.
 */
#include "kode_region.h"

#include "sdkconfig.h"

#if CONFIG_KODEOS_BOOT_ROLE_OS
#include "kdrv_slot.h"
#include "khal_system.h"
#include "kode_log.h"

#define TAG "kode.region"
#endif

void kode_region_gate(void)
{
#if CONFIG_KODEOS_BOOT_ROLE_OS
    if ( kdrv_running_in_apps() )
    {
        kode_log_always(KODE_LOG_ERROR, TAG,
                        "this kodeOS was installed as an app: going back to the board's own");
        khal_restart_hard();
    }
#endif
}
