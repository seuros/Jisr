// SPDX-License-Identifier: BSD-3-Clause
#include "metrics.h"
#include <string.h>
#include <time.h>
#include <unistd.h>

void station(struct radio *r, int signal)
{
	r->clients++;
	if (signal >= RSSI_MIN && signal < 0) {
		r->samples++;
		r->sum += signal;
		if (signal < r->weakest) r->weakest = signal;
	}
}

void encode_radio(unsigned char out[8], const struct radio *r)
{
	out[0] = r->health;
	out[1] = r->channel;
	out[2] = r->clients >> 8;
	out[3] = r->clients;
	out[4] = r->samples >> 8;
	out[5] = r->samples;
	out[6] = r->samples ? r->sum / (int)r->samples : 0;
	out[7] = r->weakest;
}

static int field(const char *path, const char *prefix, const char *key)
{
	FILE *f = fopen(path, "r");
	if (!f) return 0;
	char line[256], value[96];
	while (fgets(line, sizeof line, f)) {
		if (!strncmp(line, prefix, strlen(prefix)) &&
		    sscanf(line + strlen(prefix), "%95s", value) == 1) {
			printf(" %s=%s", key, value);
			fclose(f);
			return 1;
		}
	}
	fclose(f);
	return 0;
}

int cpu(unsigned long long *total, unsigned long long *idle)
{
	FILE *f = fopen("/proc/stat", "r");
	if (!f) return 0;
	unsigned long long a, b, c, d, e, g, h, i;
	int n = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
		       &a, &b, &c, &d, &e, &g, &h, &i);
	fclose(f);
	if (n != 8) return 0;
	*idle = d + e;
	*total = a + b + c + *idle + g + h + i;
	return 1;
}

void print_survey(void)
{
	struct radio radios[2];
	collect(radios);
	for (unsigned i = 0; i < 2; i++) {
		struct radio *r = &radios[i];
		if (r->health != UP) continue;
		printf("%u %d", r->channel < 15 ? 2 : 5, r->weakest);
		for (unsigned j = 0; j < SURVEY_CHANNELS; j++)
			printf(" %d", (int)r->survey[j] - 1);
		puts("");
	}
}

void print_metrics(void)
{
	const char *states[] = {"unknown", "down", "up", "degraded"};
	struct radio prev[2], radios[2];
	struct timespec start, end;
	unsigned long long total, idle, total2, idle2;
	int sampled = cpu(&total, &idle);
	collect(prev);
	clock_gettime(CLOCK_MONOTONIC, &start);
	sleep(1);
	collect(radios);
	clock_gettime(CLOCK_MONOTONIC, &end);
	double elapsed = end.tv_sec - start.tv_sec + (end.tv_nsec - start.tv_nsec) / 1e9;
	printf("system");
	if (sampled && cpu(&total2, &idle2) && total2 > total && idle2 >= idle)
		printf(" cpu_pct=%.1f", 100.0 - 100.0*(idle2-idle)/(total2-total));
	field("/proc/uptime", "", "uptime_s");
	field("/proc/loadavg", "", "load1");
	field("/proc/meminfo", "MemAvailable:", "available_kib");
	field("/proc/meminfo", "MemTotal:", "total_kib");
	if (!field("/sys/class/net/eth0/speed", "", "eth0_mbps"))
		field("/sys/class/net/lan/speed", "", "lan_mbps");
	field("/etc/openwrt_release", "DISTRIB_RELEASE=", "firmware");
	puts("");
	for (int i = 0; i < 2; i++) {
		struct radio *r = &radios[i], *p = &prev[i];
		printf("phy%d %s channel=%u clients=%u samples=%u ", i, states[r->health],
		       r->channel, r->clients, r->samples);
		if (r->samples)
			printf("avg=%d weakest=%d dBm", r->sum / (int)r->samples, r->weakest);
		else printf("RSSI=n/a");
		if (r->noise) printf(" noise_dbm=%d", r->noise);
		if (r->active && r->has_busy && r->busy <= r->active)
			printf(" busy_pct=%.1f", 100.0 * r->busy / r->active);
		if (p->health == UP && r->health == UP && p->clients == r->clients &&
		    r->channel == p->channel && r->tx >= p->tx && r->rx >= p->rx &&
		    r->retries >= p->retries && r->failed >= p->failed && elapsed > 0)
			printf(" tx_bps=%.0f rx_bps=%.0f retries_s=%.1f failures_s=%.1f",
			       8.0*(r->tx-p->tx)/elapsed, 8.0*(r->rx-p->rx)/elapsed,
			       (r->retries-p->retries)/elapsed, (r->failed-p->failed)/elapsed);
		puts("");
		for (unsigned j = 0; j < r->n; j++) {
			struct bss *b = &r->bss[j];
			printf(" bss=%u clients=%u ssid_hex=", b->index, b->clients);
			for (unsigned k = 0; k < b->len; k++) printf("%02x", b->ssid[k]);
			puts("");
		}
	}
}
