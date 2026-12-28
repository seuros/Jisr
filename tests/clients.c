// SPDX-License-Identifier: BSD-3-Clause
#include "../src/clients.h"
#undef NDEBUG
#include <assert.h>
#include <string.h>

int main(void)
{
	unsigned char offer[32] = {0}, buf[1048];
	memcpy(offer+16, "\xff\x06\0\4JST1\xff\x06\0\4JST1", 16);
	assert(!clients_offer(offer, 24, NULL));
	assert(!clients_offer(offer, 24, "0"));
	assert(!clients_offer(offer, 23, "1"));
	assert(!clients_offer(offer, 32, "1"));
	assert(clients_offer(offer, 24, "1"));
	struct clients state = {0};
	struct radio phy[2] = {{.health=UP}, {.health=UP}};
	phy[0].clients = phy[0].tracked = 1;
	phy[0].assoc[0] = (struct association){.index=3, .mac={2,3,4,5,6,7},
						.signal=-55, .seconds=42};
	const unsigned char expected[] = {
		0,16,0,0,0,0,0,0,0,0,0,9,7,0,19,0,255,6,0,12,'J','S','T','1',
		0,0,0,1,1,201,0,42
	};
	assert(clients_frame(buf, 7, &state, phy) == sizeof expected);
	assert(!memcmp(buf, expected, sizeof expected));
	phy[1].health = DEGRADED;
	assert(!clients_frame(buf, 8, &state, phy));
	phy[1].health = UP;
	phy[0].assoc[0].seconds++;
	assert(clients_frame(buf, 8, &state, phy) == 32 && buf[27] == 1);
	phy[0].assoc[0].seconds = 1;
	assert(clients_frame(buf, 9, &state, phy) == 32 && buf[27] == 2);
	phy[0].clients = 0;
	assert(!clients_frame(buf, 10, &state, phy));
	phy[0].tracked = 0;
	assert(clients_frame(buf, 10, &state, phy) == 24);
	for (unsigned i=0; i<2; i++) {
		phy[i].clients = phy[i].tracked = 64;
		for (unsigned j=0; j<64; j++) phy[i].assoc[j].mac[0] = j;
	}
	assert(clients_frame(buf, 11, &state, phy) == sizeof buf);
	assert(buf[27] == 3 && buf[13] == 4 && buf[14] == 11);
}
