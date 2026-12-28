// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <stdio.h>
#include <stdint.h>
struct association {
	unsigned char mac[6];
	signed char signal;
	unsigned index, seconds, valid;
	uint64_t counters[4];
};
struct bss {
	int power, has_power;
	unsigned width;
	unsigned index, freq, clients, len;
	unsigned char ssid[32];
};

enum health { UNKNOWN, DOWN, UP, DEGRADED };
struct radio {
	unsigned caps, has_caps;
	unsigned channel, clients, samples;
	int sum, weakest;
	enum health health;
	unsigned bands, n;
	struct bss bss[8];
	int noise;
	unsigned long long active, busy, tx, rx, packets, retries, failed;
	int has_busy;
	unsigned survey[7]; /* 1 + busy percent; zero means no measurement */
	unsigned freq, current_index, tracked;
	struct association assoc[64]; /* local only; suppress rates on overflow */
};
void station(struct radio *r, int signal);
void collect(struct radio radios[2]);
int station_watch(void);
int station_changed(int fd);
void encode_radio(unsigned char out[8], const struct radio *r);
void print_metrics(void);
void print_survey(void);
int cpu(unsigned long long *total, unsigned long long *idle);
