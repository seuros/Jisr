// SPDX-License-Identifier: BSD-3-Clause
#include "config.h"
#include "vendor.h"
#include <string.h>

/* Called only after the normal Configuration Status response parser succeeds. */
int config_offer(const unsigned char *p, size_t n)
{
	int seen = 0, radio = 0;
	for (size_t i = 16; i < n;) {
		if (n-i < 4) return 0;
		unsigned len = 256u*p[i+2] + p[i+3];
		if (len > n-i-4) return 0;
		unsigned id = vendor_id(256u*p[i] + p[i+1], p+i+4, len);
		if (id == ID_JSC1) {
			if (seen || len != 10 || memcmp(p+i+10, "JSC1", 4)) return 0;
			seen = 1;
		} else if (id == ID_JRC2) {
			radio = !radio && len == 10 && !memcmp(p+i+10, "JRC2", 4) ? 1 : -1;
		}
		i += 4+len;
	}
	return seen ? CAN_SSID | (radio == 1 ? CAN_RADIO : 0) : 0;
}

static unsigned transition(struct transaction *t, uint32_t id, unsigned op,
                           const struct target *target, int64_t now)
{
	if (t->phase == APPLY && now >= t->expires) t->phase = EXPIRED;
	if (!id || id < t->id) return 2;
	if (op == CHECK && id > t->id) {
		if (t->phase == APPLY) return 3;
		t->id = id;
		t->phase = CHECK;
		t->target = *target;
		t->result = manage(t, CHECK) ? 4 : 0;
		return t->result;
	}
	if (id != t->id || memcmp(&t->target, target, sizeof *target)) return 2;
	if (t->phase == EXPIRED) return 5;
	if (t->phase == op) return t->result;
	if (t->result || (op == APPLY ? t->phase != CHECK :
	    (op != CONFIRM && op != CANCEL) || t->phase != APPLY)) return 2;
	if (manage(t, op)) {
		t->phase = FAILED;
		return t->result = 4;
	}
	t->phase = op;
	if (op == APPLY) t->expires = now + 120000;
	return 0;
}

/* One bounded Configuration Update Request, in-place response. The buffer
 * must hold CONFIG_REPLY bytes. */
int config_request(struct transaction *t, unsigned char *p, size_t n, int64_t now)
{
	if (n < 38 || n > 69 || memcmp(p, (unsigned char[12]){0,16,[11]=7}, 12) ||
	    p[13] || p[14] != n-13 || p[15] || p[18] || p[19] != n-20 ||
	    !(t->capabilities & CAN_SSID)) return 0;
	unsigned kind = vendor_id(256u*p[16] + p[17], p+20, n-20);
	uint32_t id = (uint32_t)p[30]<<24 | (uint32_t)p[31]<<16 | p[32]<<8 | p[33];
	unsigned op = p[34];
	struct target target = {0};
	int valid;
	if (kind == ID_JRC2 && n == 40 && (t->capabilities & CAN_RADIO) && !memcmp(p+26,"JRC2",4)) {
		target.phy = p[35];
		target.band = p[36];
		unsigned ch = target.channel = p[37];
		unsigned w = target.width = p[38];
		target.power = p[39];
		valid = target.phy <= 1 && target.power <= 20 && (ch || w || target.power) &&
		        (!w || (target.band == 5 && (w == 20 || w == 40 || w == 80))) &&
		        ((target.band == 2 && (!ch || ch == 1 || ch == 6 || ch == 11)) ||
		         (target.band == 5 && (!ch || ch == 36 || ch == 44)));
	} else if (kind == ID_JSC1 && !memcmp(p+26,"JSC1",4)) {
		target.mask = p[35];
		size_t len = n-37;
		memcpy(target.ssid, p+37, len);
		valid = p[36] == len && target.mask && target.mask <= 3 &&
		        target.ssid[0] != ' ' && target.ssid[len-1] != ' ' &&
		        strspn(target.ssid,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ._-") == len;
	} else return 0;
	unsigned status = valid && op && op <= CANCEL ? transition(t, id, op, &target, now) : 1;
	unsigned char ack[11];
	memcpy(ack, p+26, 10); /* magic, transaction, step and target */
	ack[10] = status;
	p[11] = 8;
	p[14] = CONFIG_REPLY - 13;
	/* RFC 5415 8.5 requires a Result Code: 12 is failure, service retained. */
	memcpy(p+16, (unsigned char[8]){0,33,0,4,0,0,0,status ? 12 : 0}, 8);
	vendor_element(p+24, CONFIG_REPLY - 24, JISR_PEN, kind, ack, sizeof ack);
	return CONFIG_REPLY;
}
