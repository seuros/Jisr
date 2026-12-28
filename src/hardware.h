// SPDX-License-Identifier: BSD-3-Clause
#pragma once

struct hardware {
	const char *model, *revision;
	char hostname[64];
	unsigned char radio[2];
};

extern struct hardware hw;
int detect_hardware(void);
