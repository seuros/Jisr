// SPDX-License-Identifier: BSD-3-Clause
#include "../src/metrics.h"
#include <string.h>

int main(void)
{
	struct radio r = {.health = UP, .channel = 36};
	station(&r, -45);
	station(&r, 0);
	station(&r, -65);
	unsigned char out[8];
	encode_radio(out, &r);
	return memcmp(out, (unsigned char[]){2,36,0,3,0,2,201,191}, 8) != 0;
}
