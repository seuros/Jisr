// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include "config.h"

enum { POWER_PACKET = 24 };
/* Session state. Zero on rejoin; "allowed" is the AP owner's opt-in. Clear
 * "answered" when another request intervenes, as its sequence can come round. */
struct power {
	int allowed, answered;
	uint8_t request[POWER_PACKET], response[POWER_PACKET];
};
/* One standard Tx Power update, in-place response. Zero if it is not one,
 * or if its outcome is unknown: the caller must end the session. */
size_t power_request(struct power *s, const struct transaction *pending,
                     uint8_t *packet, size_t n, int64_t now);
