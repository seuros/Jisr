// SPDX-License-Identifier: BSD-3-Clause
#include "config.h"
#include <string.h>

/* Called only after the normal Configuration Status response parser succeeds. */
int config_offer(const unsigned char *p, size_t n)
{
	int seen = 0, radio = 0;
	for (size_t i = 16; i < n;) {
		if (n-i < 4) return 0;
		unsigned len = 256u*p[i+2] + p[i+3];
		if (len > n-i-4) return 0;
		if (p[i] == 255 && p[i+1] == 3) {
			if (seen || len != 4 || memcmp(p+i+4, "JSC1", 4)) return 0;
			seen = 1;
		} else if (p[i] == 255 && p[i+1] == 4) {
			radio = !radio && len == 4 && !memcmp(p+i+4, "JRC1", 4) ? 1 : -1;
		}
		i += 4+len;
	}
	return seen ? JSC1 | (radio == 1 ? JRC1 : 0) : 0;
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

/* One bounded Configuration Update Request, in-place response. */
int config_request(struct transaction *t, unsigned char *p, size_t n, int64_t now)
{
	if (n < 32 || n > 63 || memcmp(p, (unsigned char[12]){0,16,[11]=7}, 12) ||
	    p[13] || p[14] != n-13 || p[15] || p[16] != 255 ||
	    p[18] || p[19] != n-20 || !(t->capabilities & JSC1)) return 0;
	uint32_t id = (uint32_t)p[24]<<24 | (uint32_t)p[25]<<16 | p[26]<<8 | p[27];
	unsigned op = p[28];
	struct target target = {0};
	int valid;
	if (p[17] == 4 && n == 33 && (t->capabilities & JRC1) && !memcmp(p+20,"JRC1",4)) {
		target.phy = p[29];
		target.band = p[30];
		unsigned ch = target.channel = p[31];
		target.power = p[32];
		valid = target.phy <= 1 && target.power <= 20 && (ch || target.power) &&
		        ((target.band == 2 && (!ch || ch == 1 || ch == 6 || ch == 11)) ||
		         (target.band == 5 && (!ch || ch == 36 || ch == 44)));
	} else if (p[17] == 3 && !memcmp(p+20,"JSC1",4)) {
		target.mask = p[29];
		size_t len = n-31;
		memcpy(target.ssid, p+31, len);
		valid = p[30] == len && target.mask && target.mask <= 3 &&
		        target.ssid[0] != ' ' && target.ssid[len-1] != ' ' &&
		        strspn(target.ssid,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ._-") == len;
	} else return 0;
	unsigned status = valid && op && op <= CANCEL ? transition(t, id, op, &target, now) : 1;
	p[11] = 8;
	p[14] = 18;
	p[19] = 11;
	p[30] = status;
	return 31;
}
