// SPDX-License-Identifier: BSD-3-Clause
#include "txpower.h"
#include "hardware.h"
#include <string.h>

enum { REJECTED = 12, NO_SERVICE = 13 };

/* Four steps of at most nine seconds: an answer must leave the controller's
 * 60-second session enough time for the next 15-second Echo. */
enum { STEP_SECONDS = 9 };

/* Same results as manage(). Nothing is rejected unless it was rolled back. */
static int set_power(struct transaction *t)
{
	if (manage(t, CHECK)) return 1;
	int err = manage(t, APPLY);
	if (err) return err;
	if (!manage(t, CONFIRM)) return 0;
	return manage(t, CANCEL) ? -1 : 1;
}

/* RFC 5416 5.9, 6.18: one element per request, so nothing applies partially. */
size_t power_request(struct power *s, const struct transaction *pending,
                     uint8_t *p, size_t n, int64_t now)
{
	if (n != POWER_PACKET ||
	    memcmp(p, (uint8_t[12]){[1]=16, [11]=7}, 12) ||
	    memcmp(p+13, (uint8_t[]){0,11,0,4,17,0,4}, 7) ||
	    !p[20] || p[20] > 31) return 0;
	if (s->answered && !memcmp(s->request, p, n)) {
		memcpy(p, s->response, n);
		return n;
	}
	memcpy(s->request, p, n);

	/* Join announced PHY i as Radio ID i+1. Ignore the reserved octet and
	 * take only exact whole-dBm settings in 1..20. */
	unsigned phy = p[20] - 1, mw = 256u*p[22] + p[23];
	unsigned dbm = mw == 10 ? 10 : mw == 100 ? 20 : 0;
	unsigned band = phy > 1 ? 0 : hw.radio[phy] == 13 ? 2 : hw.radio[phy] == 10 ? 5 : 0;
	int busy = pending->phase == APPLY && now < pending->expires;
	unsigned result = REJECTED;
	if (s->allowed && (pending->capabilities & CAN_RADIO) && !busy && band && dbm) {
		struct transaction t = {.limit = STEP_SECONDS,
			.target = {.phy=phy, .band=band, .power=dbm}};
		int err = set_power(&t);
		if (err < 0) return 0; /* unknown: never claim either outcome */
		result = !err ? 0 : radio_up(phy) ? REJECTED : NO_SERVICE;
	}
	p[11] = 8;
	memcpy(p+16, (uint8_t[]){0,33,0,4,0,0,0,result}, 8);
	memcpy(s->response, p, n);
	s->answered = 1;
	return n;
}
