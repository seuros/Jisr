// SPDX-License-Identifier: BSD-3-Clause
#include "../src/txpower.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); exit(1); } } while (0)
static unsigned calls, fail, down, expected;
static int service(void) { return !down; }
int manage(struct transaction *t, unsigned op)
{
	REQUIRE(t->target.phy == 0 && t->target.band == 5 && !t->target.channel);
	REQUIRE(t->target.power == expected);
	calls = calls*10 + op;
	return op == fail;
}

int main(int argc, char **argv)
{
	REQUIRE(argc == 2);
	FILE *f = fopen(argv[1], "r");
	REQUIRE(f);
	struct power_binding b = {2,0,5,20};
	uint8_t v[6][24], p[32];
	for (unsigned i=0; i<6; i++)
		for (unsigned j=0; j<24; j++) REQUIRE(fscanf(f,"%2hhx",&v[i][j]) == 1);
	char extra;
	REQUIRE(fscanf(f," %c",&extra) == EOF);
	fclose(f);
	expected = 20;
	struct power_trial trial = {.binding=b};
	for (int retry=0; retry<2; retry++) {
		memcpy(p,v[0],24);
		REQUIRE(power_trial_request(&trial,p,24,retry,service) == 24);
		REQUIRE(!memcmp(p,v[1],24) && calls == 123);
	}
	memcpy(p,v[0],24);
	p[23] = 10;
	REQUIRE(!power_trial_request(&trial,p,24,0,service));
	trial = (struct power_trial){0};
	memcpy(p,v[0],24);
	REQUIRE(!power_trial_request(&trial,p,24,0,service));
	trial.binding = b;
	REQUIRE(power_trial_request(&trial,p,24,1,service) == 24 && p[23] == 12);
	REQUIRE(calls == 123);
	for (unsigned i=0; i<6; i+=2) {
		calls = 0;
		down = i == 4;
		memcpy(p,v[i],24);
		REQUIRE(power_update(p,24,&b,service) == 24 && !memcmp(p,v[i+1],24));
		REQUIRE(calls == (i == 0 ? 123 : i == 2 ? 0 : 124));
	}
	down = calls = 0;
	memcpy(p,v[0],24);
	for (size_t n=0; n<24; n++) REQUIRE(!power_update(p,n,&b,service));
	memcpy(p+24,p+16,8);
	p[14] = 19;
	REQUIRE(!power_update(p,32,&b,service));
	for (unsigned i=0; i<20; i++) {
		if (i == 12) continue;
		memcpy(p,v[0],24);
		p[i] ^= 1;
		REQUIRE(!power_update(p,24,&b,service));
	}
	for (unsigned i=0; i<65536; i++) {
		if (i == 100) continue;
		memcpy(p,v[0],24);
		p[22] = i>>8;
		p[23] = i;
		REQUIRE(power_update(p,24,&b,service) == 24 && p[23] == 12);
	}
	memcpy(p,v[0],24);
	p[20] = 1;
	REQUIRE(power_update(p,24,&b,service) == 24 && p[23] == 12 && !calls);
	b.approved_dbm = expected = 10;
	for (fail=0; fail<=CONFIRM; fail++) {
		calls = 0;
		memcpy(p,v[2],24);
		p[21] = 255;
		REQUIRE(power_update(p,24,&b,service) == 24 && p[23] == (fail ? 12 : 0));
		REQUIRE((calls == (unsigned[]){123,1,12,1234}[fail]));
	}
}
