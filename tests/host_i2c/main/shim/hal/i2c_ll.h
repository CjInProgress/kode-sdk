/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file i2c_ll.h
 * @brief The part of ESP-IDF's I2C register layer that khal_i2c_esp.c uses.
 */
#ifndef HOST_I2C_HAL_I2C_LL_H_
#define HOST_I2C_HAL_I2C_LL_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t cleared;                            /**< Times its pending interrupts were dropped. */
} i2c_dev_t;

extern i2c_dev_t g_i2c_hw[];                     /**< The controllers.           */

#define I2C_LL_GET_HW(n)           (&g_i2c_hw[(n)])   /**< Controller @p n.      */
#define I2C_LL_MASTER_EVENT_INTR   0x5A5         /**< A master's interrupts.     */

void i2c_ll_clear_intr_mask(i2c_dev_t *hw, uint32_t mask);

#ifdef __cplusplus
}
#endif

#endif /* HOST_I2C_HAL_I2C_LL_H_ */
