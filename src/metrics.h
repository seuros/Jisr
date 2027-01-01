// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <stdio.h>
#include <stdint.h>
enum { RADIOS = 2, BSS_MAX = 8, STATIONS_MAX = 64, SURVEY_CHANNELS = 7 };
/* RFC 5416 6.25 radio types: 802.11b, a, g and n bits. */
enum { RADIO_2GHZ = 1 | 4 | 8, RADIO_5GHZ = 2 | 8 };
enum { CAP_HT40 = 1, CAP_VHT = 2 };
enum { RSSI_MIN = -127 };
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
	struct bss bss[BSS_MAX];
	int noise;
	unsigned long long active, busy, tx, rx, packets, retries, failed;
	int has_busy;
	unsigned survey[SURVEY_CHANNELS]; /* 1 + busy percent; zero means no measurement */
	unsigned freq, current_index, tracked;
	struct association assoc[STATIONS_MAX]; /* local only; suppress rates on overflow */
};
/* 2 or 5, or zero unless frequency and channel agree. */
static inline unsigned radio_band(const struct radio *r)
{
	if (r->freq >= 2412 && r->freq <= 2484 && r->channel <= 14) return 2;
	if (r->freq >= 5000 && r->freq < 5900 && r->channel > 14) return 5;
	return 0;
}
void station(struct radio *r, int signal);
void collect(struct radio radios[RADIOS]);
int station_watch(void);
int station_changed(int fd);
void encode_radio(unsigned char out[8], const struct radio *r);
void print_metrics(void);
void print_survey(void);
int cpu(unsigned long long *total, unsigned long long *idle);
