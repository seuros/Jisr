// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Same window as the rollback watchdog in jisr-manage. */
enum { CONFIRM_MS = 120000, POWER_MAX_DBM = 20 };
enum { CAN_SSID = 1, CAN_RADIO = 2, CONFIG_REPLY = 45 };
enum { CHECK=1, APPLY, CONFIRM, CANCEL, EXPIRED, FAILED };
struct target {
	unsigned char mask, phy, band, channel, width, power;
	char ssid[33];
};
struct transaction {
	uint32_t id;
	unsigned phase, result, capabilities;
	struct target target;
	char token[33], revision[65];
	int64_t expires;
	unsigned limit; /* seconds per step; zero means the default */
};
int config_offer(const unsigned char *p, size_t n);
int config_request(struct transaction *t, unsigned char *p, size_t n, int64_t now);
/* Zero on success, 1 if the helper refused, -1 if its outcome is unknown. */
int manage(struct transaction *t, unsigned op);
/* Nonzero when the driver reports the PHY up, one second from now. */
int radio_up(unsigned phy);
