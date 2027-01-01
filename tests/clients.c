// SPDX-License-Identifier: BSD-3-Clause
#include "../src/clients.h"
#undef NDEBUG
#include <assert.h>
#include <string.h>

int main(void)
{
	unsigned char offer[44] = {0}, buf[1054];
	const unsigned char one[] = {0,37,0,10,0,1,10,221,0,6,'J','S','T','1'};
	memcpy(offer+16, one, 14);
	memcpy(offer+30, one, 14);
	assert(!clients_offer(offer, 30, NULL));
	assert(!clients_offer(offer, 30, "0"));
	assert(!clients_offer(offer, 29, "1"));
	assert(!clients_offer(offer, 44, "1"));
	assert(clients_offer(offer, 30, "1"));
	offer[23] ^= 1; /* foreign PEN */
	assert(!clients_offer(offer, 30, "1"));
	struct clients state = {0};
	struct radio phy[2] = {{.health=UP}, {.health=UP}};
	phy[0].clients = phy[0].tracked = 1;
	phy[0].assoc[0] = (struct association){.index=3, .mac={2,3,4,5,6,7},
						.signal=-55, .seconds=42};
	const unsigned char expected[] = {
		0,16,0,0,0,0,0,0,0,0,0,9,7,0,25,0,0,37,0,18,0,1,10,221,0,6,'J','S','T','1',
		0,0,0,1,1,201,0,42
	};
	assert(clients_frame(buf, 7, &state, phy) == sizeof expected);
	assert(!memcmp(buf, expected, sizeof expected));
	phy[1].health = DEGRADED;
	assert(!clients_frame(buf, 8, &state, phy));
	phy[1].health = UP;
	phy[0].assoc[0].seconds++;
	assert(clients_frame(buf, 8, &state, phy) == 38 && buf[33] == 1);
	phy[0].assoc[0].seconds = 1;
	assert(clients_frame(buf, 9, &state, phy) == 38 && buf[33] == 2);
	phy[0].clients = 0;
	assert(!clients_frame(buf, 10, &state, phy));
	phy[0].tracked = 0;
	assert(clients_frame(buf, 10, &state, phy) == 30);
	for (unsigned i=0; i<2; i++) {
		phy[i].clients = phy[i].tracked = 64;
		for (unsigned j=0; j<64; j++) phy[i].assoc[j].mac[0] = j;
	}
	assert(clients_frame(buf, 11, &state, phy) == sizeof buf);
	assert(buf[33] == 3 && buf[13] == 4 && buf[14] == 17);
}
