// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include "metrics.h"

enum { JSR_SHORT = 20, JSR_FULL = 224, JSR_DRIVER = 248 };
struct snapshot {
	struct radio phy[2];
	uint64_t ms;
	unsigned long long total, idle;
	unsigned uptime, available, memory, speed;
	int has_uptime, has_cpu;
	char release[33];
};
struct sampler {
	struct snapshot last;
	unsigned char cached[JSR_FULL];
	unsigned size, seq;
};
void sample_system(struct snapshot *s);
void jsr_encode(unsigned char *out, const struct snapshot *now, const struct snapshot *prev);
