// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include <stddef.h>
#include "jsr1.h"
int join_ac(const char *, const char *, const char *, const char *, const char *, const char *, int);
size_t join_request(unsigned char *buf, const char *serial, const unsigned char *id,
		    const void *ipv4);
struct ac_name {
	unsigned char bytes[512];
	size_t length;
	int metrics;
	int config;
	int clients;
	struct sampler sampler;
};
int response(const unsigned char *p, size_t n, unsigned char seq, struct ac_name *ac);
size_t progress_request(unsigned char *buf, unsigned type, unsigned char seq,
			      struct ac_name *ac);
int progress_response(const unsigned char *p, size_t n, unsigned type, unsigned char seq,
		      unsigned *interval, int *metrics);
int discover(const char *address, const char *serial);
