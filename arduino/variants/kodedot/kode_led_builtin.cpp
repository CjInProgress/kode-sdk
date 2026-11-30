/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file kode_led_builtin.cpp
 * @brief LED_BUILTIN answered with the SDK's RGB LED: Arduino's pinMode(), digitalWrite() and digitalRead()
 *        for that one number, the core's own for every other pin.
 */
#include <stdint.h>

#include "Arduino.h"
#include "kode.h"

/* The core's own functions, defined in esp32-hal-gpio.c and declared in no header; the names are the core's.
 * Its pinMode(), digitalWrite() and digitalRead() are weak aliases of them, which the three below replace. */
extern "C" void __pinMode(uint8_t pin, uint8_t mode);
extern "C" void __digitalWrite(uint8_t pin, uint8_t val);
extern "C" int __digitalRead(uint8_t pin);

/** The level written last to LED_BUILTIN, LOW before any. */
static uint8_t s_led_level = LOW;

/**
 * @brief Arduino's pinMode(): nothing for LED_BUILTIN, whose LED needs no set-up; the core's for any other pin.
 * @param pin  The pin.
 * @param mode The mode, as Arduino's.
 */
extern "C" void ARDUINO_ISR_ATTR pinMode(uint8_t pin, uint8_t mode)
{
    if ( LED_BUILTIN != pin )
    {
        __pinMode(pin, mode);
    }
}

/**
 * @brief Arduino's digitalWrite(): for LED_BUILTIN, LOW switches the LED off and any other value lights it
 *        white, and the level is kept for digitalRead(); the core's for any other pin.
 *
 * What kode_led_off() and kode_led_set_color() return is not read: a refusal (from an interrupt handler, or
 * with the LED's owner busy) leaves the LED as it was, as a pin with nothing on it would.
 *
 * Where a pin write is instant, a write to LED_BUILTIN is a call of kode.h: it waits up to KODE_LED_BOUND_MS
 * for the LED's owner to take it, it starts the calling task's kode_error() afresh, and from an app's own
 * Active Object it is refused and logs an error.
 * @param pin The pin.
 * @param val The level.
 */
extern "C" void ARDUINO_ISR_ATTR digitalWrite(uint8_t pin, uint8_t val)
{
    if ( LED_BUILTIN == pin )
    {
        s_led_level = val;
        if ( LOW == val )
        {
            static_cast<void>(kode_led_off());
        }
        else
        {
            static_cast<void>(kode_led_set_color(KODE_WHITE));
        }
    }
    else
    {
        __digitalWrite(pin, val);
    }
}

/**
 * @brief Arduino's digitalRead(): for LED_BUILTIN the level written last, LOW before any; the core's for any
 *        other pin.
 * @param pin The pin.
 * @return The level.
 */
extern "C" int ARDUINO_ISR_ATTR digitalRead(uint8_t pin)
{
    int level = LOW;

    if ( LED_BUILTIN == pin )
    {
        level = static_cast<int>(s_led_level);
    }
    else
    {
        level = __digitalRead(pin);
    }
    return level;
}
