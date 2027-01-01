// SPDX-License-Identifier: BSD-3-Clause
#include "config.h"
#include "capwap.h"
#include "metrics.h"
#include "vendor.h"
#include <string.h>

/* A request holds one vendor element, whose data starts with a four-letter
 * name, the transaction ID, the step and the target. */
enum {
	VALUE = MSG_ELEMENTS + ELEMENT_HEADER,
	NAME = MSG_ELEMENTS + VENDOR_HEADER,
	TRANSACTION = NAME + 4,
	STEP = TRANSACTION + 4,
	TARGET = STEP + 1,
	RADIO_END = TARGET + 5,
	SSID = TARGET + 2,
	SSID_MAX = 32
};
/* The reply is a Result Code, then the request up to the first target byte
 * and a status. */
enum { RESULT_SIZE = ELEMENT_HEADER + 4, ECHOED = TARGET + 1 - NAME };
/* Status in the reply. */
enum { DONE, INVALID, OUT_OF_ORDER, BUSY, REFUSED, TIMED_OUT };

/* Called only after the normal Configuration Status response parser succeeds. */
int config_offer(const unsigned char *p, size_t n)
{
	int seen = 0, radio = 0;
	for (size_t i = MSG_ELEMENTS; i < n;) {
		if (n-i < ELEMENT_HEADER) return 0;
		unsigned len = 256u*p[i+2] + p[i+3];
		if (len > n-i-ELEMENT_HEADER) return 0;
		unsigned id = vendor_id(256u*p[i] + p[i+1], p+i+ELEMENT_HEADER, len);
		if (id == ID_JSC1) {
			if (seen || len != OFFER_SIZE || memcmp(p+i+VENDOR_HEADER, "JSC1", 4)) return 0;
			seen = 1;
		} else if (id == ID_JRC2) {
			radio = !radio && len == OFFER_SIZE && !memcmp(p+i+VENDOR_HEADER, "JRC2", 4) ? 1 : -1;
		}
		i += ELEMENT_HEADER+len;
	}
	return seen ? CAN_SSID | (radio == 1 ? CAN_RADIO : 0) : 0;
}

static unsigned transition(struct transaction *t, uint32_t id, unsigned op,
                           const struct target *target, int64_t now)
{
	if (t->phase == APPLY && now >= t->expires) t->phase = EXPIRED;
	if (!id || id < t->id) return OUT_OF_ORDER;
	if (op == CHECK && id > t->id) {
		if (t->phase == APPLY) return BUSY;
		t->id = id;
		t->phase = CHECK;
		t->target = *target;
		t->result = manage(t, CHECK) ? REFUSED : DONE;
		return t->result;
	}
	if (id != t->id || memcmp(&t->target, target, sizeof *target)) return OUT_OF_ORDER;
	if (t->phase == EXPIRED) return TIMED_OUT;
	if (t->phase == op) return t->result;
	if (t->result || (op == APPLY ? t->phase != CHECK :
	    (op != CONFIRM && op != CANCEL) || t->phase != APPLY)) return OUT_OF_ORDER;
	if (manage(t, op)) {
		t->phase = FAILED;
		return t->result = REFUSED;
	}
	t->phase = op;
	if (op == APPLY) t->expires = now + CONFIRM_MS;
	return DONE;
}

/* One bounded Configuration Update Request, in-place response. The buffer
 * must hold CONFIG_REPLY bytes. */
int config_request(struct transaction *t, unsigned char *p, size_t n, int64_t now)
{
	if (n < SSID + 1 || n > SSID + SSID_MAX || memcmp(p, (unsigned char[12]){0,16,[MSG_TYPE]=CONFIG_UPDATE_REQUEST}, MSG_SEQ) ||
	    p[MSG_LENGTH] || p[MSG_LENGTH+1] != n-MSG_LENGTH || p[MSG_FLAGS] || p[VALUE-2] || p[VALUE-1] != n-VALUE ||
	    !(t->capabilities & CAN_SSID)) return 0;
	unsigned kind = vendor_id(256u*p[MSG_ELEMENTS] + p[MSG_ELEMENTS+1], p+VALUE, n-VALUE);
	uint32_t id = (uint32_t)p[TRANSACTION]<<24 | (uint32_t)p[TRANSACTION+1]<<16 |
	              p[TRANSACTION+2]<<8 | p[TRANSACTION+3];
	unsigned op = p[STEP];
	struct target target = {0};
	int valid;
	if (kind == ID_JRC2 && n == RADIO_END && (t->capabilities & CAN_RADIO) && !memcmp(p+NAME,"JRC2",4)) {
		target.phy = p[TARGET];
		target.band = p[TARGET+1];
		unsigned ch = target.channel = p[TARGET+2];
		unsigned w = target.width = p[TARGET+3];
		target.power = p[TARGET+4];
		valid = target.phy < RADIOS && target.power <= POWER_MAX_DBM && (ch || w || target.power) &&
		        (!w || (target.band == 5 && (w == 20 || w == 40 || w == 80))) &&
		        ((target.band == 2 && (!ch || ch == 1 || ch == 6 || ch == 11)) ||
		         (target.band == 5 && (!ch || ch == 36 || ch == 44)));
	} else if (kind == ID_JSC1 && !memcmp(p+NAME,"JSC1",4)) {
		target.mask = p[TARGET];
		size_t len = n-SSID;
		memcpy(target.ssid, p+SSID, len);
		valid = p[SSID-1] == len && target.mask && target.mask <= 3 &&
		        target.ssid[0] != ' ' && target.ssid[len-1] != ' ' &&
		        strspn(target.ssid,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ._-") == len;
	} else return 0;
	unsigned status = valid && op && op <= CANCEL ? transition(t, id, op, &target, now) : INVALID;
	unsigned char ack[ECHOED + 1];
	memcpy(ack, p+NAME, ECHOED);
	ack[ECHOED] = status;
	p[MSG_TYPE] = CONFIG_UPDATE_REQUEST + 1;
	p[MSG_LENGTH+1] = CONFIG_REPLY - MSG_LENGTH;
	/* RFC 5415 8.5 requires a Result Code. */
	memcpy(p+MSG_ELEMENTS, (unsigned char[RESULT_SIZE]){0,RESULT_CODE,0,4,0,0,0,status ? REJECTED : 0}, RESULT_SIZE);
	vendor_element(p+MSG_ELEMENTS+RESULT_SIZE, CONFIG_REPLY - MSG_ELEMENTS - RESULT_SIZE, JISR_PEN, kind, ack, sizeof ack);
	return CONFIG_REPLY;
}
