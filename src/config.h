// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <stddef.h>
#include <stdint.h>

enum { JSC1 = 1, JRC1 = 2, CONFIG_REPLY = 45 };
enum { CHECK=1, APPLY, CONFIRM, CANCEL, EXPIRED, FAILED };
struct target {
	unsigned char mask, phy, band, channel, power;
	char ssid[33];
};
struct transaction {
	uint32_t id;
	unsigned phase, result, capabilities;
	struct target target;
	char token[33], revision[65];
	int64_t expires;
};
int config_offer(const unsigned char *p, size_t n);
int config_request(struct transaction *t, unsigned char *p, size_t n, int64_t now);
int manage(struct transaction *t, unsigned op);
