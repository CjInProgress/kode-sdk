/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file fakes.h
 * @brief What the stand-in under khal_i2c_esp.c records, and the bus it models.
 */
#ifndef HOST_I2C_FAKES_H_
#define HOST_I2C_FAKES_H_

#include <stdbool.h>
#include <stdint.h>

#define FAKE_HERE    0x6BU   /**< The one address with a device behind it. */
#define FAKE_EMPTY   0x15U   /**< An address nobody holds.                 */
#define FAKE_VALUE   0x06U   /**< What every register of that device reads. */

extern bool     g_refuse_bus;    /**< The controller will not start.                          */
extern bool     g_refuse_dev;    /**< The driver will not take a device.                      */
extern bool     g_stuck;         /**< The driver refuses the transfer before it starts.       */
extern uint32_t g_buses;         /**< Buses up.                                               */
extern uint32_t g_xfers;         /**< Transfers started since fake_reset().                   */
extern uint32_t g_dropped;       /**< Times a controller's pending interrupts were dropped.   */
extern uint32_t g_addr_asked;    /**< The last address the probe's device was moved to.       */

extern int32_t  g_lock_depth;    /**< +1 per lock, -1 per unlock.                             */
extern uint32_t g_viol_lock;     /**< Transfers started, or completions dropped, by nobody holding the bus. */
extern uint32_t g_viol_pending;  /**< Transfers that ended with the completion of the one before. */

/** @brief Forget what was counted; the buses and the devices stay. */
void fake_reset(void);

#endif /* HOST_I2C_FAKES_H_ */
