/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file kode_region.h
 * @brief The kodeOS that was started as an app; private to this component.
 */
#ifndef KODE_REGION_H_
#define KODE_REGION_H_

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Give the board back when this kodeOS runs from the apps region.
 *
 * A kodeOS has no slot there: it aborts on the first question about its own
 * partition, and started by a sticky request it would do so for ever. It
 * resets the chip with khal_restart_hard(), which retires the request, so the
 * board's own kodeOS boots. Call it first in kode_init(), before anything is
 * written to flash. In the app role there is nothing to ask.
 */
void kode_region_gate(void);

#ifdef __cplusplus
}
#endif

#endif /* KODE_REGION_H_ */
