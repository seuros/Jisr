// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include "metrics.h"

struct client_id {
	unsigned char mac[6];
	unsigned index, seconds;
	uint32_t token;
};
struct clients {
	struct client_id ids[2][64];
	unsigned count[2];
	uint32_t serial;
};
int clients_offer(const unsigned char *buf, size_t n, const char *enabled);
size_t clients_frame(unsigned char out[1054], unsigned char seq,
		     struct clients *state, const struct radio phy[2]);
