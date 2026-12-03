/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file fake_idf.c
 * @brief ESP-IDF's I2C master driver, the GPIO driver and the mutex, as one bus.
 *
 * One device answers on the bus, at FAKE_HERE. The driver's fault is modelled
 * at its worst: every transfer nobody acknowledged leaves its completion
 * pending, and the transfer after it takes that for its own - it answers
 * ESP_OK, whoever it was for, and a read leaves the buffer as it was. Only
 * dropping the controller's pending interrupts ends that.
 *
 * Two witnesses count what the seam must never let happen: a transfer, or a
 * drop, by somebody not holding the bus (g_viol_lock), and a transfer that
 * ended with another one's completion (g_viol_pending).
 */
#include "fakes.h"

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "hal/i2c_ll.h"
#include "soc/soc_caps.h"

#include "kbsp_board.h"
#include "khal_sync.h"

#define FAKE_DEVS  8U   /**< Devices the bus takes. */

struct i2c_master_bus_t {
    uint32_t on;        /**< Not read. */
};

struct i2c_master_dev_t {
    uint16_t addr;      /**< Where it is. */
};

bool      g_refuse_bus;
bool      g_refuse_dev;
bool      g_stuck;
uint32_t  g_buses;
uint32_t  g_xfers;
uint32_t  g_dropped;
uint32_t  g_addr_asked;
int32_t   g_lock_depth;
uint32_t  g_viol_lock;
uint32_t  g_viol_pending;
i2c_dev_t g_i2c_hw[SOC_HP_I2C_NUM];

static struct i2c_master_bus_t s_bus;
static struct i2c_master_dev_t s_devs[FAKE_DEVS];
static uint32_t                s_devs_n;
static bool                    s_pending;   /**< A completion nobody took. */
static uint8_t                 s_mutex;     /**< Its address is the one mutex handed out. */

void fake_reset(void)
{
    g_refuse_bus   = false;
    g_refuse_dev   = false;
    g_stuck        = false;
    g_xfers        = 0U;
    g_dropped      = 0U;
    g_addr_asked   = 0U;
    g_lock_depth   = 0;
    g_viol_lock    = 0U;
    g_viol_pending = 0U;
    s_pending      = false;
}

/** @brief Count a touch of the bus by somebody not holding it. */
static void witness(void)
{
    if ( 1 != g_lock_depth )
    {
        ++g_viol_lock;
    }
}

/** @brief One transfer: what it answers, and whether it moved anything. */
static esp_err_t xfer(i2c_master_dev_handle_t dev, bool *moved)
{
    esp_err_t err = ESP_OK;

    witness();
    ++g_xfers;
    *moved = false;
    if ( g_stuck )
    {
        err = ESP_ERR_INVALID_STATE;
    }
    else if ( s_pending )
    {
        s_pending = false;
        ++g_viol_pending;
    }
    else if ( FAKE_HERE == dev->addr )
    {
        *moved = true;
    }
    else
    {
        s_pending = true;
        err = ESP_ERR_INVALID_RESPONSE;
    }
    return err;
}

/* ---- The I2C master driver ------------------------------------------------ */

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t *cfg, i2c_master_bus_handle_t *out)
{
    (void)cfg;
    if ( g_refuse_bus )
    {
        return ESP_ERR_NOT_FOUND;
    }
    ++g_buses;
    *out = &s_bus;
    return ESP_OK;
}

esp_err_t i2c_del_master_bus(i2c_master_bus_handle_t bus)
{
    (void)bus;
    --g_buses;
    return ESP_OK;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t *cfg,
                                    i2c_master_dev_handle_t *out)
{
    (void)bus;
    if ( g_refuse_dev || (FAKE_DEVS <= s_devs_n) )
    {
        return ESP_ERR_NO_MEM;
    }
    s_devs[s_devs_n].addr = cfg->device_address;
    *out = &s_devs[s_devs_n];
    ++s_devs_n;
    return ESP_OK;
}

esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t dev)
{
    (void)dev;
    return ESP_OK;
}

esp_err_t i2c_master_device_change_address(i2c_master_dev_handle_t dev, uint16_t addr, int ms)
{
    (void)ms;
    witness();
    g_addr_asked = addr;
    dev->addr    = addr;
    return ESP_OK;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev, const uint8_t *out, size_t n, int ms)
{
    bool moved = false;

    (void)out; (void)n; (void)ms;
    return xfer(dev, &moved);
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t dev, const uint8_t *out, size_t n,
                                      uint8_t *in, size_t m, int ms)
{
    bool            moved = false;
    esp_err_t const err   = xfer(dev, &moved);

    (void)out; (void)n; (void)ms;
    if ( moved )
    {
        for ( size_t i = 0U; m > i; ++i )
        {
            in[i] = (uint8_t)FAKE_VALUE;
        }
    }
    return err;
}

esp_err_t i2c_master_execute_defined_operations(i2c_master_dev_handle_t dev, i2c_operation_job_t *ops,
                                                size_t n, int ms)
{
    bool moved = false;

    (void)ms;
    if ( (2U != n) || (I2C_MASTER_CMD_START != ops[0].command) || (I2C_MASTER_CMD_STOP != ops[1].command) )
    {
        return ESP_ERR_INVALID_ARG;
    }
    return xfer(dev, &moved);
}

void i2c_ll_clear_intr_mask(i2c_dev_t *hw, uint32_t mask)
{
    ++g_dropped;
    ++hw->cleared;
    if ( (I2C_LL_GET_HW(KBSP_I2C_BOARD) == hw) && ((uint32_t)I2C_LL_MASTER_EVENT_INTR == mask) )
    {
        witness();
        s_pending = false;
    }
}

/* ---- The GPIO driver: both lines up, always ------------------------------- */

esp_err_t gpio_config(const gpio_config_t *cfg)
{
    (void)cfg;
    return ESP_OK;
}

esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level)
{
    (void)pin; (void)level;
    return ESP_OK;
}

int gpio_get_level(gpio_num_t pin)
{
    (void)pin;
    return 1;
}

esp_err_t gpio_reset_pin(gpio_num_t pin)
{
    (void)pin;
    return ESP_OK;
}

/* ---- The mutex ------------------------------------------------------------ */

khal_mutex_t khal_mutex_create(void)
{
    return &s_mutex;
}

void khal_mutex_lock(khal_mutex_t m)
{
    (void)m;
    ++g_lock_depth;
}

void khal_mutex_unlock(khal_mutex_t m)
{
    (void)m;
    --g_lock_depth;
}
