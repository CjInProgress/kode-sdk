/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file sntp_stub.h
 * @brief What kdrv_net asked of the time client in this binary.
 */
#ifndef SNTP_STUB_H_
#define SNTP_STUB_H_

/** @brief Forget the calls counted so far. */
void sntp_stub_reset(void);

/**
 * @brief How many times the client was made.
 * @return esp_netif_sntp_init() calls since sntp_stub_reset().
 */
unsigned sntp_stub_inits(void);

/**
 * @brief How many times the client was taken down.
 * @return esp_netif_sntp_deinit() calls since sntp_stub_reset().
 */
unsigned sntp_stub_deinits(void);

#endif /* SNTP_STUB_H_ */
