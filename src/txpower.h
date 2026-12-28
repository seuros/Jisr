// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include "config.h"

/* Offline only. One approved binding from the current session, not a PHY guess. */
struct power_binding {
	uint8_t radio, phy, band, approved_dbm;
};
/* Zero on rejoin. Arm once per approved operation, never per retry. */
struct power_trial {
	struct power_binding binding;
	uint8_t request[24], response[24];
	int answered;
};
size_t power_trial_request(struct power_trial *trial, uint8_t *packet, size_t n,
                           int legacy_busy, int (*service_up)(void));
size_t power_update(uint8_t *packet, size_t n, const struct power_binding *binding,
                    int (*service_up)(void));
