/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file gpio.h
 * @brief The part of ESP-IDF's GPIO driver that khal_i2c_esp.c uses.
 */
#ifndef HOST_I2C_DRIVER_GPIO_H_
#define HOST_I2C_DRIVER_GPIO_H_

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int gpio_num_t;                          /**< IDF's pin number type.     */

#define GPIO_MODE_INPUT_OUTPUT_OD  7             /**< In, and out with open drain. */
#define GPIO_PULLUP_ENABLE         1             /**< The pull-up on.            */
#define GPIO_PULLDOWN_DISABLE      0             /**< The pull-down off.         */
#define GPIO_INTR_DISABLE          0             /**< No interrupt.              */

typedef struct {
    uint64_t pin_bit_mask;                       /**< Which pins.                */
    int      mode;                               /**< In, out or both.           */
    int      pull_up_en;                         /**< The pull-up.               */
    int      pull_down_en;                       /**< The pull-down.             */
    int      intr_type;                          /**< The interrupt.             */
} gpio_config_t;

esp_err_t gpio_config(const gpio_config_t *cfg);
esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level);
int       gpio_get_level(gpio_num_t pin);
esp_err_t gpio_reset_pin(gpio_num_t pin);

#ifdef __cplusplus
}
#endif

#endif /* HOST_I2C_DRIVER_GPIO_H_ */
