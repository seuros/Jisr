// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include "metrics.h"

struct hardware {
	const char *model, *revision;
	char hostname[64];
	unsigned char radio[RADIOS];
};

extern struct hardware hw;
int detect_hardware(void);
