/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file khal_i2c_esp.c
 * @brief khal_i2c on ESP-IDF's I2C master driver.
 */
#include "khal_i2c.h"

#include <string.h>

#include "esp_err.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_rom_sys.h"
#include "hal/i2c_ll.h"     /* the controller's pending interrupts - see khal_i2c_drop_pending() */

#include "kbsp_board.h"
#include "kbsp_pins.h"
#include "khal_sync.h"
#include "kode_log.h"
#include "soc/soc_caps.h"

_Static_assert(KBSP_I2C_BOARD < (uint32_t)SOC_HP_I2C_NUM,
               "KBSP_I2C_BOARD must name one of the chip's HP I2C controllers");

#define TAG               "khal.i2c"
#define I2C_TIMEOUT_MS    100     /**< Longest a transaction may take. */
#define I2C_GLITCH_CYCLES 7U      /**< Pulses shorter than this many clock cycles are ignored. */
#define I2C_PROBE_HZ      100000U /**< A probe's clock: one every device keeps up with. */
#define I2C_ADDR_MAX      0x7FU   /**< The highest 7-bit address. */

#define I2C_FREE_PULSES   18U     /**< Clocks given to a device holding SDA: nine are the rule, twice to be sure. */
#define I2C_FREE_HALF_US  5U      /**< Half a clock of them: 100 kHz. */

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_i2c_probe; /**< The device the probes go through, moved to each address. */
static khal_mutex_t            s_i2c_lock;  /**< Held from a transfer's start until what it left pending is dropped. */

/**
 * @brief Free a bus a device was left holding, before the driver takes it.
 *
 * A reset of this chip does not reset the devices: on the battery they stay up
 * and one left in the middle of a read goes on holding SDA low for clocks that
 * never come, and then nothing on the bus answers until the battery is taken
 * off. Clocks by hand end its byte, and a STOP ends the transaction. The levels
 * are said, for a bus this does not free: SCL low or both low is no device
 * waiting for clocks, but a short or a rail that is down.
 */
static void i2c_bus_free(void)
{
    const gpio_config_t io = {
        .pin_bit_mask = (1ULL << KBSP_PIN_I2C_SDA) | (1ULL << KBSP_PIN_I2C_SCL),
        .mode         = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };

    if ( ESP_OK != gpio_config(&io) )
    {
        return;
    }
    (void)gpio_set_level(KBSP_PIN_I2C_SDA, 1);
    (void)gpio_set_level(KBSP_PIN_I2C_SCL, 1);
    esp_rom_delay_us(50U);

    int const sda0 = gpio_get_level(KBSP_PIN_I2C_SDA);
    int const scl0 = gpio_get_level(KBSP_PIN_I2C_SCL);

    if ( (0 == sda0) && (0 != scl0) )
    {
        uint32_t n = 0U;

        while ( (I2C_FREE_PULSES > n) && (0 == gpio_get_level(KBSP_PIN_I2C_SDA)) )
        {
            (void)gpio_set_level(KBSP_PIN_I2C_SCL, 0);
            esp_rom_delay_us(I2C_FREE_HALF_US);
            (void)gpio_set_level(KBSP_PIN_I2C_SCL, 1);
            esp_rom_delay_us(I2C_FREE_HALF_US);
            ++n;
        }
        /* A STOP: SDA up while SCL is up. */
        (void)gpio_set_level(KBSP_PIN_I2C_SCL, 0);
        esp_rom_delay_us(I2C_FREE_HALF_US);
        (void)gpio_set_level(KBSP_PIN_I2C_SDA, 0);
        esp_rom_delay_us(I2C_FREE_HALF_US);
        (void)gpio_set_level(KBSP_PIN_I2C_SCL, 1);
        esp_rom_delay_us(I2C_FREE_HALF_US);
        (void)gpio_set_level(KBSP_PIN_I2C_SDA, 1);
        esp_rom_delay_us(I2C_FREE_HALF_US);
        KLOG_W(TAG, "SDA was held low: %u clocks given, SDA now %d", (unsigned)n,
               gpio_get_level(KBSP_PIN_I2C_SDA));
    }
    else if ( (0 == sda0) || (0 == scl0) )
    {
        KLOG_E(TAG, "the bus is down: SDA %d, SCL %d (a short, or its rail is off)", sda0, scl0);
    }
    else
    {
        KLOG_D(TAG, "the bus is free: SDA %d, SCL %d", sda0, scl0);
    }
    /* Given back: driven by hand they are ESP-IDF's reserved outputs, and the
     * I2C driver would take them saying "GPIO 4 is not usable". The reset
     * leaves the pull-ups up, so the bus stays idle until the driver has it. */
    (void)gpio_reset_pin(KBSP_PIN_I2C_SDA);
    (void)gpio_reset_pin(KBSP_PIN_I2C_SCL);
}

kode_status_t khal_i2c_init(void)
{
    /* No lock: the first call runs in an AO's initial transition, and QP runs
     * those one after another on kode_init()'s task. */
    kode_status_t st = KODE_OK;
    if ( NULL == s_bus )
    {
        const i2c_master_bus_config_t cfg = {
            .i2c_port                     = (i2c_port_num_t)KBSP_I2C_BOARD,
            .sda_io_num                   = KBSP_PIN_I2C_SDA,
            .scl_io_num                   = KBSP_PIN_I2C_SCL,
            .clk_source                   = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt            = I2C_GLITCH_CYCLES,
            .flags.enable_internal_pullup = true,
        };
        const i2c_device_config_t probe = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address  = 0U,
            .scl_speed_hz    = I2C_PROBE_HZ,
        };
        esp_err_t err = ESP_ERR_NO_MEM;

        i2c_bus_free();

        if ( NULL == s_i2c_lock )
        {
            s_i2c_lock = khal_mutex_create();
        }
        if ( NULL != s_i2c_lock )
        {
            err = i2c_new_master_bus(&cfg, &s_bus);
        }
        if ( ESP_OK == err )
        {
            err = i2c_master_bus_add_device(s_bus, &probe, &s_i2c_probe);
        }
        if ( ESP_OK == err )
        {
            KLOG_D(TAG, "I2C%u up (SDA=%u SCL=%u @%luHz)",
                   (unsigned)KBSP_I2C_BOARD,
                   (unsigned)KBSP_PIN_I2C_SDA, (unsigned)KBSP_PIN_I2C_SCL,
                   (unsigned long)KBSP_I2C_FREQ_HZ);
        }
        else
        {
            if ( NULL != s_bus )
            {
                (void)i2c_del_master_bus(s_bus);
            }
            s_bus = NULL;
            st = KODE_ERROR;
            KLOG_E(TAG, "the bus would not come up (%s)", esp_err_to_name(err));
        }
    }
    return st;
}

/* cppcheck-suppress misra-c2012-8.7 ; the vendor components outside this tree call it */
i2c_master_bus_handle_t khal_i2c_bus(void)
{
    return s_bus;
}

void khal_i2c_drop_pending(uint32_t ctrl)
{
    if ( (uint32_t)SOC_HP_I2C_NUM > ctrl )
    {
        /* cppcheck-suppress [misra-c2012-10.4,misra-c2012-10.8,misra-c2012-12.2] ; IDF's own macros for the controller and its interrupts */
        i2c_ll_clear_intr_mask(I2C_LL_GET_HW(ctrl), (uint32_t)I2C_LL_MASTER_EVENT_INTR);
    }
}

kode_status_t khal_i2c_ask(khal_i2c_dev_t dev, uint32_t ctrl, uint32_t timeout_ms)
{
    i2c_operation_job_t ops[] = {
        { .command = I2C_MASTER_CMD_START },
        { .command = I2C_MASTER_CMD_STOP },
    };
    esp_err_t const err = i2c_master_execute_defined_operations(dev, ops, sizeof(ops) / sizeof(ops[0]),
                                                                (int)timeout_ms);
    kode_status_t st = KODE_OK;

    if ( ESP_OK != err )
    {
        khal_i2c_drop_pending(ctrl);
        st = KODE_ERROR;
        if ( ESP_ERR_INVALID_RESPONSE == err )
        {
            st = KODE_IO_ERROR;
        }
    }
    return st;
}

bool khal_i2c_probe(uint16_t addr, uint32_t timeout_ms)
{
    bool found = false;

    /* Over the limit, the driver keeps its own lock for good. */
    if ( (NULL != s_bus) && (I2C_ADDR_MAX >= addr) )
    {
        khal_mutex_lock(s_i2c_lock);
        if ( i2c_master_device_change_address(s_i2c_probe, addr, (int)timeout_ms) == ESP_OK )
        {
            found = ( KODE_OK == khal_i2c_ask(s_i2c_probe, (uint32_t)KBSP_I2C_BOARD, timeout_ms) );
        }
        khal_mutex_unlock(s_i2c_lock);
    }
    return found;
}

kode_status_t khal_i2c_add(uint16_t addr, khal_i2c_dev_t *out)
{
    if ( (NULL == s_bus) || (NULL == out) )
    {
        return KODE_ERROR;
    }
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = addr,
        .scl_speed_hz    = KBSP_I2C_FREQ_HZ,
    };
    esp_err_t const err = i2c_master_bus_add_device(s_bus, &cfg, out);
    if ( ESP_OK != err )
    {
        return KODE_ERROR;
    }
    return KODE_OK;
}

kode_status_t khal_i2c_remove(khal_i2c_dev_t dev)
{
    if ( NULL == dev )
    {
        return KODE_OK;
    }
    if ( i2c_master_bus_rm_device(dev) != ESP_OK )
    {
        return KODE_ERROR;
    }
    return KODE_OK;
}

/**
 * @brief End a transfer: drop what it left pending if it failed, and give the bus back.
 * @param err The driver's answer.
 * @return KODE_OK, or KODE_ERROR when the bus said no.
 */
static kode_status_t i2c_end(esp_err_t err)
{
    kode_status_t st = KODE_OK;

    if ( ESP_OK != err )
    {
        khal_i2c_drop_pending((uint32_t)KBSP_I2C_BOARD);
        st = KODE_ERROR;
    }
    khal_mutex_unlock(s_i2c_lock);
    return st;
}

/**
 * @brief Write @p len bytes to @p dev, with the bus held meanwhile.
 * @param dev The device.
 * @param buf The bytes.
 * @param len How many.
 * @return KODE_OK, or KODE_ERROR when the bus said no.
 */
static kode_status_t i2c_write(khal_i2c_dev_t dev, const uint8_t *buf, size_t len)
{
    khal_mutex_lock(s_i2c_lock);
    return i2c_end(i2c_master_transmit(dev, buf, len, I2C_TIMEOUT_MS));
}

kode_status_t khal_i2c_write_reg(khal_i2c_dev_t dev, uint8_t reg, uint8_t val)
{
    uint8_t const buf[2] = { reg, val };

    return i2c_write(dev, buf, sizeof(buf));
}

kode_status_t khal_i2c_read_reg(khal_i2c_dev_t dev, uint8_t reg,
                                uint8_t *buf, size_t len)
{
    khal_mutex_lock(s_i2c_lock);
    return i2c_end(i2c_master_transmit_receive(dev, &reg, 1U, buf, len, I2C_TIMEOUT_MS));
}

kode_status_t khal_i2c_write_regs(khal_i2c_dev_t dev, uint8_t reg,
                                  const uint8_t *buf, size_t len)
{
    uint8_t frame[1U + KHAL_I2C_BURST_MAX];

    if ( (NULL == buf) || (0U == len) || (KHAL_I2C_BURST_MAX < len) )
    {
        return KODE_DENIED;
    }
    frame[0] = reg;
    (void)memcpy(&frame[1], buf, len);
    return i2c_write(dev, frame, len + 1U);
}
