/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file khal_exp.c
 * @brief khal_exp's table: portable, no lock, one owner.
 */
#include "khal_exp.h"

#include <string.h>

#include "kbsp_exp.h"
#include "khal_exp_port.h"
#include "khal_pwm.h"
#include "kode_log.h"

#define TAG "khal.exp"   /**< This file's log tag. */

/** @brief What one pin holds. */
typedef struct {
    khal_exp_mode_t mode;     /**< What the pin is doing. */
    const char     *tag;      /**< LENT only: who holds it. */
    khal_pwm_t      pwm;      /**< PWM only: the channel khal_pwm handed out. */
    khal_gpio_pull_t pulled;  /**< IN only: the pull it was made an input with. */
    bool            irq;      /**< IN only: an interrupt is attached to it. */
} slot_t;

static slot_t s_pin[KBSP_EXP_COUNT];   /**< One per pin, in kbsp's order. */
/** @brief Who holds each of KBSP_EXP_CTRL's controllers; NULL while free. */
static const char *s_ctrl_tag[KBSP_EXP_CTRL_COUNT];

/* The header speaks khal_pwm's duty unit, so a duty passes through unscaled. */
_Static_assert(KHAL_EXP_PWM_DUTY_MAX == KHAL_PWM_DUTY_MAX,
               "khal_exp and khal_pwm must count duty in the same tenths of a percent");

/* idx_of() subtracts the first IO, which maps pins onto kbsp's table only while both agree. */
_Static_assert(KHAL_EXP_IO_FIRST == KBSP_EXP_IO_FIRST, "the first pin is kbsp's table's");
_Static_assert(KBSP_EXP_COUNT == ((KHAL_EXP_IO_LAST - KHAL_EXP_IO_FIRST) + 1U),
               "kbsp's table and the pin range must be the same header");

/**
 * @brief Say, once and in the same words, that a pin is not a header pin.
 * @param ask The call that was refused, for the operator reading the log.
 * @param io The pin as it was asked for.
 */
static void deny_pos(const char *ask, uint8_t io)
{
    KLOG_D(TAG, "%s IO%u: the header has pins %u..%u", ask, (unsigned)io,
           (unsigned)KHAL_EXP_IO_FIRST, (unsigned)KHAL_EXP_IO_LAST);
}

/**
 * @brief IO number to table index.
 * @param io The pin as it was asked for.
 * @return The index, or KBSP_EXP_COUNT when out of range.
 */
static size_t idx_of(uint8_t io)
{
    if ( ((uint8_t)KHAL_EXP_IO_FIRST > io) || ((uint8_t)KHAL_EXP_IO_LAST < io) )
    {
        return KBSP_EXP_COUNT;
    }
    return (size_t)io - (size_t)KHAL_EXP_IO_FIRST;
}

/**
 * @brief Take a pin out of its mode, giving back its ADC channel or PWM channel.
 * @param i The table index.
 * @return KODE_OK; KODE_DENIED for a LENT pin, which only khal_exp_return() ends.
 */
static kode_status_t leave_mode(size_t i)
{
    slot_t * const s = &s_pin[i];

    if ( KHAL_EXP_LENT == s->mode )
    {
        KLOG_D(TAG, "IO%u is lent to %s; return it first", (unsigned)(i + KHAL_EXP_IO_FIRST), s->tag);
        return KODE_DENIED;
    }
    if ( KHAL_EXP_ADC == s->mode )
    {
        khal_exp_port_adc_close(KBSP_EXP[i].adc_chan);
    }
    if ( KHAL_EXP_PWM == s->mode )
    {
        khal_pwm_close(s->pwm);
    }
    s->mode = KHAL_EXP_FREE;
    s->tag  = NULL;
    s->pulled = KHAL_GPIO_PULL_NONE;
    s->irq    = false;
    return KODE_OK;
}

kode_status_t khal_exp_init(void)
{
    for ( size_t i = 0U; KBSP_EXP_COUNT > i; ++i )
    {
        /* A re-init voids loans, which leave_mode() would refuse; a loan holds no channel or slot. */
        if ( KHAL_EXP_LENT == s_pin[i].mode )
        {
            s_pin[i].mode = KHAL_EXP_FREE;
            s_pin[i].tag  = NULL;
        }
        /* Cannot refuse now; it closes the ADC channel or the PWM channel. */
        (void)leave_mode(i);
        khal_gpio_release(KBSP_EXP[i].gpio);
    }
    for ( size_t c = 0U; KBSP_EXP_CTRL_COUNT > c; ++c )
    {
        s_ctrl_tag[c] = NULL;
    }
    return KODE_OK;
}

kode_status_t khal_exp_input(uint8_t io, khal_gpio_pull_t pull)
{
    size_t const i = idx_of(io);
    if ( KBSP_EXP_COUNT <= i )
    {
        deny_pos("input on", io);
        return KODE_DENIED;
    }
    if ( leave_mode(i) != KODE_OK )
    {
        return KODE_DENIED;
    }
    if ( khal_gpio_input(KBSP_EXP[i].gpio, pull) != KODE_OK )
    {
        return KODE_ERROR;
    }
    s_pin[i].mode   = KHAL_EXP_IN;
    /* cppcheck-suppress misra-c2012-7.3 ; `pull` is the parameter, not the suffix of a literal */
    s_pin[i].pulled = pull;
    return KODE_OK;
}

kode_status_t khal_exp_output(uint8_t io, bool level)
{
    size_t const i = idx_of(io);
    if ( KBSP_EXP_COUNT <= i )
    {
        deny_pos("output on", io);
        return KODE_DENIED;
    }
    if ( leave_mode(i) != KODE_OK )
    {
        return KODE_DENIED;
    }
    if ( khal_gpio_output(KBSP_EXP[i].gpio, level) != KODE_OK )
    {
        return KODE_ERROR;
    }
    s_pin[i].mode = KHAL_EXP_OUT;
    return KODE_OK;
}

kode_status_t khal_exp_write(uint8_t io, bool level)
{
    size_t const i = idx_of(io);
    if ( KBSP_EXP_COUNT <= i )
    {
        deny_pos("write on", io);
        return KODE_DENIED;
    }
    if ( KHAL_EXP_OUT != s_pin[i].mode )
    {
        KLOG_D(TAG, "write on IO%u: it is not an output", (unsigned)io);
        return KODE_DENIED;
    }
    return khal_gpio_write(KBSP_EXP[i].gpio, level);
}

/* khal_exp_level() and khal_exp_info() log nothing: `exp` polls all fourteen. */
bool khal_exp_level(uint8_t io)
{
    size_t const i = idx_of(io);
    if ( KBSP_EXP_COUNT <= i )
    {
        return false;
    }
    if ( (KHAL_EXP_IN != s_pin[i].mode) && (KHAL_EXP_OUT != s_pin[i].mode) )
    {
        return false;
    }
    return khal_gpio_level(KBSP_EXP[i].gpio);
}

kode_status_t khal_exp_adc(uint8_t io)
{
    size_t const i = idx_of(io);
    if ( KBSP_EXP_COUNT <= i )
    {
        deny_pos("adc on", io);
        return KODE_DENIED;
    }
    if ( KBSP_EXP_NO_ADC == KBSP_EXP[i].adc_chan )
    {
        KLOG_D(TAG, "IO%u has no ADC channel", (unsigned)io);
        return KODE_DENIED;
    }
    if ( KHAL_EXP_ADC == s_pin[i].mode )
    {
        return KODE_OK;
    }
    if ( leave_mode(i) != KODE_OK )
    {
        return KODE_DENIED;
    }
    if ( khal_exp_port_adc_open(KBSP_EXP[i].adc_chan) != KODE_OK )
    {
        return KODE_ERROR;
    }
    s_pin[i].mode = KHAL_EXP_ADC;
    return KODE_OK;
}

kode_status_t khal_exp_adc_read(uint8_t io, uint16_t *raw, int32_t *mv,
                                bool *calibrated)
{
    size_t const i = idx_of(io);

    if ( (NULL == raw) || (NULL == mv) || (NULL == calibrated) )
    {
        KLOG_D(TAG, "adc_read on IO%u: raw, mv and calibrated are all wanted",
               (unsigned)io);
        return KODE_DENIED;
    }
    /* Filled before the table is judged: refusals print zeroes, not stack. */
    *raw        = 0U;
    *mv         = 0;
    *calibrated = false;
    if ( KBSP_EXP_COUNT <= i )
    {
        deny_pos("adc_read on", io);
        return KODE_DENIED;
    }
    if ( KHAL_EXP_ADC != s_pin[i].mode )
    {
        KLOG_D(TAG, "adc_read on IO%u: it is not an analog input",
               (unsigned)io);
        return KODE_DENIED;
    }
    return khal_exp_port_adc_read(KBSP_EXP[i].adc_chan, raw, mv, calibrated);
}

kode_status_t khal_exp_pwm(uint8_t io, uint32_t hz, uint16_t duty_x10)
{
    size_t const i = idx_of(io);
    if ( KBSP_EXP_COUNT <= i )
    {
        deny_pos("pwm on", io);
        return KODE_DENIED;
    }
    if ( (KHAL_EXP_PWM_HZ_MIN > hz) || (KHAL_EXP_PWM_HZ_MAX < hz)
        || ((uint16_t)KHAL_EXP_PWM_DUTY_MAX < duty_x10) )
    {
        KLOG_D(TAG, "IO%u: %lu Hz / %u is outside the PWM range",
               (unsigned)io, (unsigned long)hz, (unsigned)duty_x10);
        return KODE_DENIED;
    }
    if ( KHAL_EXP_PWM == s_pin[i].mode )
    {
        return khal_pwm_set(s_pin[i].pwm, hz, duty_x10);
    }
    if ( KHAL_EXP_LENT == s_pin[i].mode )
    {
        KLOG_D(TAG, "pwm on IO%u: it is lent to %s; return it first",
               (unsigned)io, s_pin[i].tag);
        return KODE_DENIED;
    }
    /* The channel before the mode change, so a refusal leaves the pin
     * exactly as it was. */
    const khal_pwm_cfg_t cfg = {
        .gpio      = KBSP_EXP[i].gpio,
        .hz        = hz,
        .bits      = KHAL_PWM_BITS_WIDEST,
        .duty_x10  = duty_x10,
        .own_timer = false,
    };
    khal_pwm_t ch = KHAL_PWM_NONE;
    kode_status_t const rc = khal_pwm_open(&cfg, &ch);
    if ( KODE_OK != rc )
    {
        KLOG_D(TAG, "IO%u: no PWM channel at %lu Hz", (unsigned)io,
               (unsigned long)hz);
        return rc;
    }
    /* Cannot refuse: LENT was refused above. */
    (void)leave_mode(i);
    s_pin[i].mode = KHAL_EXP_PWM;
    s_pin[i].pwm  = ch;
    return KODE_OK;
}

kode_status_t khal_exp_irq_attach(uint8_t io, khal_gpio_irq_t kind,
                                  khal_gpio_cb_t cb, void *arg)
{
    size_t const  i = idx_of(io);
    kode_status_t rc;

    if ( KBSP_EXP_COUNT <= i )
    {
        deny_pos("irq_attach on", io);
        return KODE_DENIED;
    }
    if ( KHAL_EXP_IN != s_pin[i].mode )
    {
        KLOG_D(TAG, "irq_attach on IO%u: it is not an input", (unsigned)io);
        return KODE_DENIED;
    }
    if ( NULL == cb )
    {
        KLOG_D(TAG, "irq_attach on IO%u: a callback is wanted", (unsigned)io);
        return KODE_DENIED;
    }
    rc = khal_gpio_irq_attach(KBSP_EXP[i].gpio, kind, cb, arg);
    if ( KODE_OK == rc )
    {
        s_pin[i].irq = true;
    }
    return rc;
}

void khal_exp_irq_enable(uint8_t io)
{
    size_t const i = idx_of(io);
    if ( KBSP_EXP_COUNT <= i )
    {
        deny_pos("irq_enable on", io);
        return;
    }
    if ( KHAL_EXP_IN != s_pin[i].mode )
    {
        KLOG_D(TAG, "irq_enable on IO%u: it is not an input", (unsigned)io);
        return;
    }
    khal_gpio_irq_enable(KBSP_EXP[i].gpio);
}

kode_status_t khal_exp_release(uint8_t io)
{
    size_t const i = idx_of(io);
    if ( KBSP_EXP_COUNT <= i )
    {
        deny_pos("release on", io);
        return KODE_DENIED;
    }
    if ( leave_mode(i) != KODE_OK )
    {
        return KODE_DENIED;
    }
    khal_gpio_release(KBSP_EXP[i].gpio);
    return KODE_OK;
}

kode_status_t khal_exp_lend(const uint8_t *io, size_t n, const char *tag,
                            uint8_t *gpio)
{
    if ( (NULL == io) || (NULL == tag) || (NULL == gpio) || (0U == n)
        || ((size_t)KBSP_EXP_COUNT < n) )
    {
        /* No tag to name here: a NULL one is exactly what this refuses. */
        KLOG_D(TAG, "lend: io, tag and gpio are wanted, and n is 1..%u",
               (unsigned)KBSP_EXP_COUNT);
        return KODE_DENIED;
    }
    /* Check every pin before marking any: all or nothing. */
    for ( size_t k = 0U; k < n; ++k )
    {
        size_t const i = idx_of(io[k]);
        if ( KBSP_EXP_COUNT <= i )
        {
            deny_pos("lend of", io[k]);
            return KODE_DENIED;
        }
        if ( KHAL_EXP_FREE != s_pin[i].mode )
        {
            KLOG_D(TAG, "IO%u is not free for %s", (unsigned)io[k], tag);
            return KODE_DENIED;
        }
    }
    for ( size_t k = 0U; k < n; ++k )
    {
        size_t const i = idx_of(io[k]);
        s_pin[i].mode = KHAL_EXP_LENT;
        s_pin[i].tag  = tag;
        gpio[k]       = KBSP_EXP[i].gpio;
    }
    return KODE_OK;
}

kode_status_t khal_exp_return(const char *tag)
{
    if ( NULL == tag )
    {
        KLOG_D(TAG, "return: a tag is wanted; it is what names the loan");
        return KODE_DENIED;
    }
    for ( size_t i = 0U; KBSP_EXP_COUNT > i; ++i )
    {
        if ( (KHAL_EXP_LENT == s_pin[i].mode) && (NULL != s_pin[i].tag)
            && (strcmp(s_pin[i].tag, tag) == 0) )
        {
            s_pin[i].mode = KHAL_EXP_FREE;
            s_pin[i].tag  = NULL;
            khal_gpio_release(KBSP_EXP[i].gpio);
        }
    }
    for ( size_t c = 0U; KBSP_EXP_CTRL_COUNT > c; ++c )
    {
        if ( (NULL != s_ctrl_tag[c]) && (strcmp(s_ctrl_tag[c], tag) == 0) )
        {
            s_ctrl_tag[c] = NULL;
        }
    }
    return KODE_OK;
}

kode_status_t khal_exp_ctrl(kbsp_exp_bus_t bus, const char *tag, uint8_t *id)
{
    if ( (NULL == tag) || (NULL == id) || (KBSP_EXP_UART < bus) )
    {
        KLOG_D(TAG, "ctrl: a kind, a tag and somewhere to put the number are wanted");
        return KODE_DENIED;
    }
    for ( size_t c = 0U; KBSP_EXP_CTRL_COUNT > c; ++c )
    {
        if ( (KBSP_EXP_CTRL[c].bus == bus) && (NULL == s_ctrl_tag[c]) )
        {
            s_ctrl_tag[c] = tag;
            *id = KBSP_EXP_CTRL[c].id;
            return KODE_OK;
        }
    }
    KLOG_D(TAG, "ctrl for %s: every one of that kind is held", tag);
    return KODE_NO_RESOURCES;
}

void khal_exp_ctrl_info(size_t idx, khal_exp_ctrl_info_t *out)
{
    if ( (NULL == out) || (KBSP_EXP_CTRL_COUNT <= idx) )
    {
        return;
    }
    out->bus = KBSP_EXP_CTRL[idx].bus;
    out->id  = KBSP_EXP_CTRL[idx].id;
    out->tag = s_ctrl_tag[idx];
}

void khal_exp_info(uint8_t io, khal_exp_info_t *out)
{
    size_t const i = idx_of(io);
    if ( (KBSP_EXP_COUNT <= i) || (NULL == out) )
    {
        return;
    }
    out->gpio = KBSP_EXP[i].gpio;
    out->adc  = (KBSP_EXP_NO_ADC != KBSP_EXP[i].adc_chan);
    out->lp   = KBSP_EXP[i].lp;
    out->mode = s_pin[i].mode;
    out->tag  = s_pin[i].tag;
    out->pulled = s_pin[i].pulled;
    out->irq    = s_pin[i].irq;
}
