// SPDX-License-Identifier: BSD-3-Clause
/* Link only into the isolated Manara loopback test agent. */
#include "../src/discovery.h"
#include <string.h>

void collect(struct radio phy[2])
{
	static unsigned sample;
	memset(phy, 0, 2 * sizeof *phy);
	phy[0].health = phy[1].health = UP;
	phy[0].channel = 1;
	phy[1].channel = 36;
	if (++sample % 2) {
		phy[0].tracked = 1;
		phy[0].assoc[0] = (struct association){.index=3,.mac={2,3,4,5,6,7},.signal=-55,.seconds=42};
		station(phy,-55);
	}
}
int station_watch(void) { return -1; }
int station_changed(int fd) { (void)fd; return 0; }

int __real_progress_response(const unsigned char *, size_t, unsigned, unsigned char, unsigned *, int *);
int __wrap_progress_response(const unsigned char *p, size_t n, unsigned type,
			     unsigned char seq, unsigned *interval, int *metrics)
{
	int ok = __real_progress_response(p, n, type, seq, interval, metrics);
	if (ok && type == 9) fputs("lab: JST1 acknowledged\n", stderr);
	return ok;
}
