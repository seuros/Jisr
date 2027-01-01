// SPDX-License-Identifier: BSD-3-Clause
#include "clients.h"
#include "vendor.h"
#include <string.h>

/* Called only after validating the authenticated Configuration Status Response. */
int clients_offer(const unsigned char *p, size_t n, const char *enabled)
{
	if (!enabled || strcmp(enabled, "1") || n < 16) return 0;
	int found = 0;
	for (size_t i = 16; i < n;) {
		if (n - i < 4) return 0;
		unsigned len = p[i+2] * 256u + p[i+3];
		if (len > n - i - 4) return 0;
		if (vendor_id(p[i] * 256u + p[i+1], p+i+4, len) == ID_JST1) {
			if (found || len != 10 || memcmp(p+i+10, "JST1", 4)) return 0;
			found = 1;
		}
		i += 4 + len;
	}
	return found;
}

/* Only complete snapshots are authoritative. Absence implies disconnection. */
size_t clients_frame(unsigned char out[1054], unsigned char seq,
		     struct clients *state, const struct radio phy[2])
{
	struct clients next = {.serial = state->serial};
	memset(out, 0, 16);
	out[1] = 16;
	out[11] = 9;
	out[12] = seq;
	size_t n = 16 + vendor_element(out+16, 14, JISR_PEN, ID_JST1, (const uint8_t *)"JST1", 4);
	for (unsigned i = 0; i < 2; i++) {
		const struct radio *r = &phy[i];
		if (r->health != UP || r->tracked != r->clients || r->tracked > 64) return 0;
		next.count[i] = r->tracked;
		for (unsigned j = 0; j < r->tracked; j++) {
			const struct association *a = &r->assoc[j];
			struct client_id *id = &next.ids[i][j];
			memcpy(id->mac, a->mac, 6);
			id->index = a->index;
			id->seconds = a->seconds;
			for (unsigned k = 0; k < j; k++)
				if (next.ids[i][k].index == a->index &&
				    !memcmp(next.ids[i][k].mac, a->mac, 6)) return 0;
			for (unsigned k = 0; k < state->count[i]; k++) {
				const struct client_id *old = &state->ids[i][k];
				if (old->index == a->index && old->seconds <= a->seconds &&
				    !memcmp(old->mac, a->mac, 6)) id->token = old->token;
			}
			if (!id->token) {
				if (next.serial == UINT32_MAX) return 0;
				id->token = ++next.serial;
			}
			for (unsigned k = 0; k < 4; k++) out[n+k] = id->token >> (24-8*k);
			out[n+4] = i+1;
			out[n+5] = a->signal < 0 ? (unsigned char)a->signal : 0;
			unsigned age = a->seconds > 65535 ? 65535 : a->seconds;
			out[n+6] = age >> 8;
			out[n+7] = age;
			n += 8;
		}
	}
	out[13] = (n-13) >> 8;
	out[14] = n-13;
	out[18] = (n-20) >> 8;
	out[19] = n-20;
	*state = next;
	return n;
}
