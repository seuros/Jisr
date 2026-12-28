// SPDX-License-Identifier: BSD-3-Clause
#include "txpower.h"
#include <string.h>

/* RFC 5416 §§5.9, 6.18. Single-element subset; no partial batch applies.
 * Caller owns authenticated Run state, serialization and retransmit cache. */
size_t power_update(uint8_t *p, size_t n, const struct power_binding *b,
                    int (*service_up)(void))
{
	if (!p || !service_up || n != 24 ||
	    memcmp(p, (uint8_t[12]){[1]=16, [11]=7}, 12) ||
	    memcmp(p+13, (uint8_t[]){0,11,0,4,17,0,4}, 7) ||
	    !p[20] || p[20] > 31) return 0;

	/* Ignore reserved octet. Only exact whole-dBm settings in 1..20. */
	unsigned mw = 256u*p[22] + p[23];
	unsigned dbm = mw == 10 ? 10 : mw == 100 ? 20 : 0;
	unsigned result = 12;
	if (b && b->radio == p[20] && b->phy <= 1 && (b->band == 2 || b->band == 5)
	    && dbm && b->approved_dbm == dbm) {
		struct transaction t = {.target = {.phy=b->phy, .band=b->band, .power=dbm}};
		if (!manage(&t, CHECK) && !manage(&t, APPLY)) {
			/* CONFIRM verifies driver power before UCI commit. The
			 * watchdog remains armed if explicit cancellation fails. */
			if (service_up() && !manage(&t, CONFIRM)) result = 0;
			else manage(&t, CANCEL);
		}
	}
	if (result && !service_up()) result = 13;
	p[11] = 8;
	memcpy(p+16, (uint8_t[]){0,33,0,4,0,0,0,result}, 8);
	return 24;
}

size_t power_trial_request(struct power_trial *t, uint8_t *p, size_t n,
                           int legacy_busy, int (*service_up)(void))
{
	if (!t || !p || n != sizeof t->request || !t->binding.radio) return 0;
	if (t->answered) {
		if (memcmp(t->request, p, n)) return 0;
		memcpy(p, t->response, n);
		return n;
	}
	memcpy(t->request, p, n);
	if (!power_update(p, n, legacy_busy ? NULL : &t->binding, service_up)) return 0;
	memcpy(t->response, p, n);
	t->answered = 1;
	return n;
}
