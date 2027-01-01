// SPDX-License-Identifier: BSD-3-Clause
#include "txpower.h"
#include "capwap.h"
#include "hardware.h"
#include <string.h>

/* Four steps of at most nine seconds: an answer must leave the controller's
 * 60-second session enough time for the next 15-second Echo. */
enum { STEP_SECONDS = 9 };
enum { RADIO_ID_MAX = 31 }; /* RFC 5415 4.3 */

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
	    memcmp(p, (uint8_t[12]){[1]=16, [MSG_TYPE]=CONFIG_UPDATE_REQUEST}, MSG_SEQ) ||
	    memcmp(p+MSG_LENGTH, (uint8_t[]){0,POWER_PACKET-MSG_LENGTH,0,TX_POWER>>8,TX_POWER&255,0,4}, 7) ||
	    !p[20] || p[20] > RADIO_ID_MAX) return 0;
	if (s->answered && !memcmp(s->request, p, n)) {
		memcpy(p, s->response, n);
		return n;
	}
	memcpy(s->request, p, n);

	/* Join announced PHY i as Radio ID i+1. Ignore the reserved octet and
	 * take only exact whole-dBm settings in 1..20. */
	unsigned phy = p[20] - 1, mw = 256u*p[22] + p[23];
	unsigned dbm = mw == 10 ? 10 : mw == 100 ? 20 : 0;
	unsigned band = phy >= RADIOS ? 0 :
		hw.radio[phy] == RADIO_2GHZ ? 2 : hw.radio[phy] == RADIO_5GHZ ? 5 : 0;
	int busy = pending->phase == APPLY && now < pending->expires;
	unsigned result = REJECTED;
	if (s->allowed && (pending->capabilities & CAN_RADIO) && !busy && band && dbm) {
		struct transaction t = {.limit = STEP_SECONDS,
			.target = {.phy=phy, .band=band, .power=dbm}};
		int err = set_power(&t);
		if (err < 0) return 0; /* unknown: never claim either outcome */
		result = !err ? 0 : radio_up(phy) ? REJECTED : NO_SERVICE;
	}
	p[MSG_TYPE] = CONFIG_UPDATE_REQUEST + 1;
	memcpy(p+MSG_ELEMENTS, (uint8_t[]){0,RESULT_CODE,0,4,0,0,0,result}, 8);
	memcpy(s->response, p, n);
	s->answered = 1;
	return n;
}
