/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file esp_rom_sys.h
 * @brief The ROM's delay, which takes no time here.
 */
#ifndef HOST_I2C_ESP_ROM_SYS_H_
#define HOST_I2C_ESP_ROM_SYS_H_

#include <stdint.h>

static inline void esp_rom_delay_us(uint32_t us)
{
    (void)us;
}

#endif /* HOST_I2C_ESP_ROM_SYS_H_ */
