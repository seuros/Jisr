// SPDX-License-Identifier: BSD-3-Clause
#include "jsr1.h"
#include <string.h>
#include <time.h>

/* JSR1 validity flags. Field offsets follow the record layout. */
enum { SYS_UPTIME = 1, SYS_CPU = 2, SYS_MEMORY = 4, SYS_SPEED = 8, SYS_RELEASE = 16 };
enum {
	PHY_BAND = 1, PHY_NOISE = 2, PHY_BUSY = 4,
	PHY_COUNTERS = 8, /* then RX, retries and failures, one bit each */
	PHY_BSS = 128,
	PHY_RATES = PHY_BUSY | PHY_COUNTERS * 15 /* need the sampling interval */
};
enum { SAMPLE_MAX_MS = 20000, AGE_SLACK_MS = 1000 };

static void put16(unsigned char *p, unsigned v)
{
	p[0] = v >> 8;
	p[1] = v;
}

static void put32(unsigned char *p, unsigned v)
{
	put16(p, v >> 16);
	put16(p + 2, v);
}

static unsigned speed(const char *path)
{
	FILE *f = fopen(path, "r");
	if (!f) return 0;
	long long v;
	int valid = fscanf(f, "%lld", &v) == 1 && v > 0 && v <= UINT32_MAX;
	fclose(f);
	return valid ? (unsigned)v : 0;
}

void sample_system(struct snapshot *s)
{
	struct timespec ts;
	if (!clock_gettime(CLOCK_MONOTONIC, &ts))
		s->ms = (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
	if (!clock_gettime(CLOCK_BOOTTIME, &ts) && (uint64_t)ts.tv_sec <= UINT32_MAX) {
		s->has_uptime = 1;
		s->uptime = ts.tv_sec;
	}
	s->has_cpu = cpu(&s->total, &s->idle);
	s->speed = speed("/sys/class/net/eth0/speed");
	if (!s->speed) s->speed = speed("/sys/class/net/lan/speed");
	char line[256];
	FILE *f = fopen("/proc/meminfo", "r");
	if (f) {
		unsigned long long available = UINT64_MAX, memory = 0;
		while (fgets(line, sizeof line, f)) {
			sscanf(line, "MemAvailable: %llu", &available);
			sscanf(line, "MemTotal: %llu", &memory);
		}
		fclose(f);
		if (available <= memory && memory <= UINT32_MAX) {
			s->available = available;
			s->memory = memory;
		}
	}
	f = fopen("/etc/openwrt_release", "r");
	if (!f) return;
	while (fgets(line, sizeof line, f)) {
		if (strncmp(line, "DISTRIB_RELEASE=", 16)) continue;
		char *v = line + 16;
		size_t n = strcspn(v, "\r\n");
		if (n >= 2 && (*v == '\'' || *v == '"') && *v == v[n-1]) {
			v++;
			n -= 2;
		}
		if (n <= RELEASE_MAX) memcpy(s->release, v, n);
		break;
	}
	fclose(f);
}

/* Reject unrepresentable products rather than wrapping on 32-bit MIPS. */
static int ratio(uint64_t delta, unsigned scale, uint64_t divisor, unsigned *v)
{
	if (!divisor || delta > UINT64_MAX / scale) return 0;
	uint64_t product = delta * scale;
	uint64_t q = product / divisor;
	if (product % divisor > (divisor - 1) / 2) q++;
	if (q > UINT32_MAX) return 0;
	*v = q;
	return 1;
}

static void system_fields(unsigned char *p, const struct snapshot *s,
			  const struct snapshot *prev, unsigned dt)
{
	unsigned flags = 0, value;
	if (s->has_uptime) { flags |= SYS_UPTIME; put32(p+4, s->uptime); }
	if (dt && s->has_cpu && prev->has_cpu && s->total > prev->total && s->idle >= prev->idle) {
		uint64_t total = s->total - prev->total, idle = s->idle - prev->idle;
		if (idle <= total && ratio(total-idle, 1000, total, &value)) {
			flags |= SYS_CPU;
			put16(p+2, value);
		}
	}
	if (s->memory && s->available <= s->memory) {
		flags |= SYS_MEMORY;
		put32(p+8, s->available);
		put32(p+12, s->memory);
	}
	if (s->speed) { flags |= SYS_SPEED; put32(p+16, s->speed); }
	size_t n = strnlen(s->release, sizeof s->release);
	if (n && n <= RELEASE_MAX && strspn(s->release,
	    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._+-") == n) {
		flags |= SYS_RELEASE;
		memcpy(p+20, s->release, n);
	}
	put16(p, flags);
}

static int complete(const struct snapshot *s, const struct radio *r)
{
	if (r->health != UP || !r->n || r->n > BSS_MAX) return 0;
	unsigned count = 0;
	for (unsigned i = 0; i < r->n; i++) {
		const struct bss *b = &r->bss[i];
		if (!b->index || b->clients > UINT16_MAX) return 0;
		count += b->clients;
		for (unsigned j = 0; j < RADIOS; j++)
			for (unsigned k = 0; k < s->phy[j].n; k++) {
				const struct bss *other = &s->phy[j].bss[k];
				if (b != other && b->index == other->index) return 0;
			}
	}
	return count == r->clients;
}

static int same_bss(const struct radio *r, const struct radio *old)
{
	if (r->freq != old->freq || r->channel != old->channel || r->n != old->n) return 0;
	for (unsigned i = 0; i < r->n; i++) {
		const struct bss *a = &r->bss[i], *b = &old->bss[i];
		if (a->index != b->index || a->freq != b->freq || a->len != b->len ||
		    memcmp(a->ssid, b->ssid, a->len)) return 0;
	}
	return 1;
}

static unsigned rates(unsigned char *p, const struct radio *r, const struct radio *old, unsigned dt)
{
	if (r->tracked != r->clients || old->tracked != old->clients ||
	    r->tracked != old->tracked) return 0;
	uint64_t delta[4] = {0}, matched = 0;
	unsigned valid = 15;
	for (unsigned i = 0; i < r->tracked; i++) {
		const struct association *a = &r->assoc[i], *b = NULL;
		for (unsigned j = 0; j < old->tracked; j++) {
			const struct association *candidate = &old->assoc[j];
			if (candidate->index == a->index && !memcmp(candidate->mac, a->mac, 6)) {
				if (matched & (UINT64_C(1) << j)) return 0;
				matched |= UINT64_C(1) << j;
				b = candidate;
				break;
			}
		}
		if (!b || a->seconds < b->seconds) return 0;
		uint64_t age = (uint64_t)(a->seconds - b->seconds) * 1000;
		if (age > dt + AGE_SLACK_MS || age + AGE_SLACK_MS < dt) return 0;
		valid &= a->valid & b->valid;
		for (unsigned k = 0; k < 4; k++) {
			uint64_t inc = a->counters[k] - b->counters[k];
			if (a->counters[k] < b->counters[k] || inc > UINT64_MAX - delta[k])
				valid &= ~(1u << k);
			else delta[k] += inc;
		}
	}
	unsigned flags = 0, value;
	for (unsigned k = 0; k < 4; k++)
		if ((valid & (1u << k)) && ratio(delta[k], k < 2 ? 8000 : 10000, dt, &value)) {
			flags |= (unsigned)PHY_COUNTERS << k;
			put32(p+8+4*k, value);
		}
	return flags;
}

void jsr_encode(unsigned char *out, const struct snapshot *now, const struct snapshot *prev)
{
	memset(out, 0, JSR_FULL);
	memcpy(out, "JSR1", 4);
	uint64_t elapsed = now->ms - prev->ms;
	unsigned dt = prev->ms && elapsed <= SAMPLE_MAX_MS ? elapsed : 0;
	system_fields(out+20, now, prev, dt);
	for (unsigned i = 0; i < RADIOS; i++) {
		const struct radio *r = &now->phy[i], *old = &prev->phy[i];
		unsigned char *p = out + 72 + 76*i;
		encode_radio(out+4+8*i, r);
		if (!r->channel) continue;
		unsigned flags = 0, value;
		p[2] = radio_band(r);
		if (p[2]) flags |= PHY_BAND;
		if (r->noise >= RSSI_MIN && r->noise < 0) { flags |= PHY_NOISE; p[3] = r->noise; }
		if (complete(now, r)) {
			flags |= PHY_BSS;
			p[24] = r->n;
			for (unsigned j = 0; j < r->n; j++) {
				put32(p+28+6*j, r->bss[j].index);
				put16(p+32+6*j, r->bss[j].clients);
			}
		}
		if (dt && same_bss(r, old)) {
			if (r->has_busy && old->has_busy && r->active > old->active &&
			    r->busy >= old->busy && r->busy-old->busy <= r->active-old->active &&
			    ratio(r->busy-old->busy, 1000, r->active-old->active, &value)) {
				flags |= PHY_BUSY;
				put16(p+6, value);
			}
			if ((flags & PHY_BSS) && complete(prev, old)) flags |= rates(p, r, old, dt);
		}
		if (flags & PHY_RATES) put16(p+4, dt);
		put16(p, flags);
	}
}
