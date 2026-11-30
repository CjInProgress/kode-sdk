/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file kode_start.cpp
 * @brief The SDK started before setup(), and its console written through Serial.
 */
#include <stddef.h>
#include <stdint.h>

#include "Arduino.h"
#include "khal_console.h"
#include "kode_init.h"

#define KODE_SERIAL_LOOK_MS 1U /**< How long a console write sleeps after a look at Serial that took nothing. */
#define KODE_SERIAL_TX_RING 4096U /**< Serial's transmit ring, bytes: a sketch's first output up to this size reaches
                                   *   the host whole while Serial does not yet read the port as open and keeps only
                                   *   what its ring holds. */

/**
 * @brief Arduino's start-up hook, run at the end of initArduino() on the main task: the SDK is up before setup().
 */
extern "C" void initVariant(void)
{
    kode_init();
}

/* Contract in khal_console.h. Serial is the cable port; the SDK reads nothing from it. Serial gets a transmit
 * ring of KODE_SERIAL_TX_RING bytes before it begins, and the sketch's own Serial.begin() keeps a ring that
 * exists. */
extern "C" void khal_console_app_init(void)
{
    (void)Serial.setTxBufferSize(KODE_SERIAL_TX_RING);
    Serial.begin();
}

/* Contract in khal_console.h. Writes only what fits in Serial's ring, so Serial.write() never waits for room
 * and the sketch's own Serial settings stay as they are. It writes whenever a cable is plugged, whether or not
 * Serial reads the port as open yet: the ring keeps what it takes until the host reads it. It stops when len
 * is taken, no cable is plugged, or wait_ms have gone by. The one wait it cannot bound is HWCDC's own lock:
 * while the sketch's own write holds it, a look or a write waits for it up to the sketch's timeout, so the
 * pass that ends past wait_ms can run over by that much. */
extern "C" size_t khal_console_app_write(const char *buf, size_t len, uint32_t wait_ms)
{
    const uint32_t start = static_cast<uint32_t>(millis());
    size_t taken = 0U;
    int32_t room = 0;
    size_t fits = 0U;
    size_t took = 0U;
    bool more = (NULL != buf) && (0U != len) && Serial.isPlugged();

    while ( more )
    {
        took = 0U;
        room = Serial.availableForWrite();
        if ( 0 < room )
        {
            fits = static_cast<size_t>(room);
            if ( (len - taken) < fits )
            {
                fits = len - taken;
            }
            took = Serial.write(reinterpret_cast<const uint8_t *>(&buf[taken]), fits);
            taken += took;
        }
        if ( (len <= taken) || !Serial.isPlugged()
             || (wait_ms <= (static_cast<uint32_t>(millis()) - start)) )
        {
            more = false;
        }
        else if ( 0U == took )
        {
            delay(KODE_SERIAL_LOOK_MS);
        }
        else
        {
            /* Something was taken: look again at once. */
        }
    }
    return taken;
}
