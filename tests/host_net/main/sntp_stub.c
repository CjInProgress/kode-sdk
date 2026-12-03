/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file sntp_stub.c
 * @brief The time client kdrv_net drives, counted: esp_netif's mock covers
 *        esp_netif.h alone, not esp_netif_sntp.h.
 */
#include "esp_netif_sntp.h"

#include "sntp_stub.h"

/** @brief How many times each call was made since sntp_stub_reset(). */
static unsigned s_inits;
static unsigned s_deinits;
static unsigned s_starts;

esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config)
{
    (void)config;
    ++s_inits;
    return ESP_OK;
}

void esp_netif_sntp_deinit(void)
{
    ++s_deinits;
}

esp_err_t esp_netif_sntp_start(void)
{
    ++s_starts;
    return ESP_OK;
}

void sntp_stub_reset(void)
{
    s_inits   = 0U;
    s_deinits = 0U;
    s_starts  = 0U;
}

unsigned sntp_stub_inits(void)
{
    return s_inits;
}

unsigned sntp_stub_deinits(void)
{
    return s_deinits;
}
