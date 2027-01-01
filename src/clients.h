// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include "capwap.h"
#include "metrics.h"
#include "vendor.h"

struct client_id {
	unsigned char mac[6];
	unsigned index, seconds;
	uint32_t token;
};
/* Headers, then one record per client. */
enum {
	CLIENT_RECORD = 8,
	CLIENTS_PACKET = MSG_ELEMENTS + VENDOR_HEADER + 4 + RADIOS * STATIONS_MAX * CLIENT_RECORD
};
struct clients {
	struct client_id ids[RADIOS][STATIONS_MAX];
	unsigned count[RADIOS];
	uint32_t serial;
};
int clients_offer(const unsigned char *buf, size_t n, const char *enabled);
size_t clients_frame(unsigned char out[CLIENTS_PACKET], unsigned char seq,
		     struct clients *state, const struct radio phy[RADIOS]);
