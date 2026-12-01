/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file i2c_master.h
 * @brief The part of ESP-IDF's I2C master driver that khal_i2c_esp.c uses.
 *
 * Names, field names and signatures are IDF's own. i2c_master_probe() is not
 * here: the seam never calls it, and a call to it does not compile.
 */
#ifndef HOST_I2C_DRIVER_I2C_MASTER_H_
#define HOST_I2C_DRIVER_I2C_MASTER_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct i2c_master_bus_t *i2c_master_bus_handle_t;   /**< A bus.                */
typedef struct i2c_master_dev_t *i2c_master_dev_handle_t;   /**< A device on one.      */
typedef int                      i2c_port_num_t;            /**< A controller's number. */

#define I2C_CLK_SRC_DEFAULT     1                /**< The clock's usual source.  */
#define I2C_ADDR_BIT_LEN_7      0                /**< 7-bit addresses.           */

typedef struct {
    i2c_port_num_t i2c_port;                     /**< The controller.            */
    int            sda_io_num;                   /**< The data pin.              */
    int            scl_io_num;                   /**< The clock pin.             */
    int            clk_source;                   /**< Where its clock comes from. */
    uint8_t        glitch_ignore_cnt;            /**< Pulses too short to count. */
    struct {
        uint32_t enable_internal_pullup : 1;     /**< The pins' own pull-ups.    */
    } flags;                                     /**< Switches.                  */
} i2c_master_bus_config_t;

typedef struct {
    int      dev_addr_length;                    /**< 7 or 10 bits.              */
    uint16_t device_address;                     /**< Where it is.               */
    uint32_t scl_speed_hz;                       /**< How fast it is talked to.  */
} i2c_device_config_t;

typedef enum {
    I2C_MASTER_CMD_START,                        /**< A start and the address.   */
    I2C_MASTER_CMD_WRITE,                        /**< Bytes out.                 */
    I2C_MASTER_CMD_READ,                         /**< Bytes in.                  */
    I2C_MASTER_CMD_STOP,                         /**< A stop.                    */
} i2c_master_command_t;

typedef struct {
    i2c_master_command_t command;                /**< One step of a transfer.    */
} i2c_operation_job_t;

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t *cfg, i2c_master_bus_handle_t *out);
esp_err_t i2c_del_master_bus(i2c_master_bus_handle_t bus);
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t *cfg,
                                    i2c_master_dev_handle_t *out);
esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t dev);
esp_err_t i2c_master_device_change_address(i2c_master_dev_handle_t dev, uint16_t addr, int ms);
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev, const uint8_t *out, size_t n, int ms);
esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t dev, const uint8_t *out, size_t n,
                                      uint8_t *in, size_t m, int ms);
esp_err_t i2c_master_execute_defined_operations(i2c_master_dev_handle_t dev, i2c_operation_job_t *ops,
                                                size_t n, int ms);

#ifdef __cplusplus
}
#endif

#endif /* HOST_I2C_DRIVER_I2C_MASTER_H_ */
