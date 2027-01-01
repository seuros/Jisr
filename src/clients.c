// SPDX-License-Identifier: BSD-3-Clause
#include "clients.h"
#include "capwap.h"
#include "vendor.h"
#include <string.h>

/* Called only after validating the authenticated Configuration Status Response. */
int clients_offer(const unsigned char *p, size_t n, const char *enabled)
{
	if (!enabled || strcmp(enabled, "1") || n < MSG_ELEMENTS) return 0;
	int found = 0;
	for (size_t i = MSG_ELEMENTS; i < n;) {
		if (n - i < ELEMENT_HEADER) return 0;
		unsigned len = p[i+2] * 256u + p[i+3];
		if (len > n - i - ELEMENT_HEADER) return 0;
		if (vendor_id(p[i] * 256u + p[i+1], p+i+ELEMENT_HEADER, len) == ID_JST1) {
			if (found || len != OFFER_SIZE || memcmp(p+i+10, "JST1", 4)) return 0;
			found = 1;
		}
		i += ELEMENT_HEADER + len;
	}
	return found;
}

/* Only complete snapshots are authoritative. Absence implies disconnection. */
size_t clients_frame(unsigned char out[CLIENTS_PACKET], unsigned char seq,
		     struct clients *state, const struct radio phy[RADIOS])
{
	struct clients next = {.serial = state->serial};
	memset(out, 0, MSG_ELEMENTS);
	out[1] = 16;
	out[MSG_TYPE] = WTP_EVENT_REQUEST;
	out[MSG_SEQ] = seq;
	size_t n = MSG_ELEMENTS + vendor_element(out+MSG_ELEMENTS, VENDOR_HEADER+4, JISR_PEN, ID_JST1, (const uint8_t *)"JST1", 4);
	for (unsigned i = 0; i < RADIOS; i++) {
		const struct radio *r = &phy[i];
		if (r->health != UP || r->tracked != r->clients || r->tracked > STATIONS_MAX) return 0;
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
			unsigned age = a->seconds > UINT16_MAX ? UINT16_MAX : a->seconds;
			out[n+6] = age >> 8;
			out[n+7] = age;
			n += CLIENT_RECORD;
		}
	}
	out[MSG_LENGTH] = (n-MSG_LENGTH) >> 8;
	out[MSG_LENGTH+1] = n-MSG_LENGTH;
	out[18] = (n-20) >> 8;
	out[19] = n-20;
	*state = next;
	return n;
}
