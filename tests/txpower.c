// SPDX-License-Identifier: BSD-3-Clause
#include "../src/txpower.h"
#include "../src/hardware.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "%d: %s\n", __LINE__, #x); exit(1); } } while (0)
struct hardware hw = {.radio = {13, 10}};
static char calls[32];
static unsigned fail, killed, down, expected;

int radio_up(unsigned phy) { REQUIRE(phy == 1); return !down; }
int manage(struct transaction *t, unsigned op)
{
	REQUIRE(t->target.phy == 1 && t->target.band == 5 && !t->target.channel && !t->target.width);
	REQUIRE(t->target.power == expected && t->limit && 4*t->limit + 1 + 15 < 60);
	sprintf(calls+strlen(calls), "%u", op);
	if (op == killed) return -1;
	return op == fail;
}

static uint8_t v[6][24], p[32];
static struct transaction idle = {.capabilities=CAN_SSID|CAN_RADIO};
static size_t ask(struct power *s, unsigned i, size_t n)
{
	*calls = 0;
	memcpy(p, v[i], 24);
	return power_request(s, &idle, p, n, 0);
}

int main(int argc, char **argv)
{
	REQUIRE(argc == 2);
	FILE *f = fopen(argv[1], "r");
	REQUIRE(f);
	for (unsigned i=0; i<6; i++)
		for (unsigned j=0; j<24; j++) REQUIRE(fscanf(f,"%2hhx",&v[i][j]) == 1);
	char extra;
	REQUIRE(fscanf(f," %c",&extra) == EOF);
	fclose(f);

	/* An identical request never repeats it. */
	struct power s = {.allowed=1};
	expected = 20;
	REQUIRE(ask(&s,0,24) == 24 && !memcmp(p,v[1],24) && !strcmp(calls,"123"));
	REQUIRE(ask(&s,0,24) == 24 && !memcmp(p,v[1],24) && !*calls);

	/* Opt-in off, a pending change, an unknown band or radio: reject untouched. */
	struct power off = {0};
	REQUIRE(ask(&off,0,24) == 24 && p[23] == 12 && !*calls);
	s = (struct power){.allowed=1};
	struct transaction pending = {.capabilities=CAN_SSID|CAN_RADIO, .phase=APPLY, .expires=120000};
	struct transaction basic = {.capabilities=CAN_SSID};
	memcpy(p,v[0],24);
	REQUIRE(power_request(&s,&basic,p,24,0) == 24 && p[23] == 12 && !*calls);
	s = (struct power){.allowed=1};
	memcpy(p,v[0],24);
	REQUIRE(power_request(&s,&pending,p,24,119999) == 24 && p[23] == 12 && !*calls);
	s = (struct power){.allowed=1};
	memcpy(p,v[0],24);
	REQUIRE(power_request(&s,&pending,p,24,120000) == 24 && !p[23] && !strcmp(calls,"123"));
	s = (struct power){.allowed=1};
	hw.radio[1] = 0;
	REQUIRE(ask(&s,0,24) == 24 && p[23] == 12 && !*calls);
	hw.radio[1] = 10;
	for (unsigned id=3; id<32; id++) {
		*calls = 0;
		memcpy(p,v[0],24);
		p[20] = id;
		REQUIRE(power_request(&s,&idle,p,24,0) == 24 && p[23] == 12 && !*calls);
	}
	for (unsigned i=0; i<65536; i++) {
		if (i == 10 || i == 100) continue;
		memcpy(p,v[0],24);
		p[22] = i>>8;
		p[23] = i;
		REQUIRE(power_request(&s,&idle,p,24,0) == 24 && p[23] == 12 && !*calls);
	}

	/* Each failing step; a request the driver never honours is cancelled. */
	expected = 10;
	for (fail=0; fail<=CONFIRM; fail++) {
		s = (struct power){.allowed=1};
		REQUIRE(ask(&s,2,24) == 24 &&
		        p[23] == (fail ? 12 : 0));
		REQUIRE(!strcmp(calls,(const char *[]){"123","1","12","1234"}[fail]));
	}
	/* Killed: refused before anything changed, otherwise nobody knows. */
	fail = 0;
	for (killed=CHECK; killed<=CANCEL; killed++) {
		s = (struct power){.allowed=1};
		fail = killed == CANCEL ? CONFIRM : 0;
		size_t n = ask(&s,2,24);
		REQUIRE(killed == CHECK || killed == CONFIRM ? n == 24 && p[23] == 12 : !n);
		REQUIRE(!strcmp(calls,(const char *[]){"1","12","1234","1234"}[killed-1]));
	}
	killed = fail = 0;
	expected = 20;
	down = 1;
	fail = CONFIRM;
	s = (struct power){.allowed=1};
	REQUIRE(ask(&s,4,24) == 24 && !memcmp(p,v[5],24) && !strcmp(calls,"1234"));
	down = fail = 0;

	/* Anything but this exact message ends the session in the caller. */
	s = (struct power){.allowed=1};
	for (size_t n=0; n<24; n++) REQUIRE(!ask(&s,0,n));
	memcpy(p,v[0],24);
	memcpy(p+24,p+16,8);
	p[14] = 19;
	REQUIRE(!power_request(&s,&idle,p,32,0));
	for (unsigned i=0; i<20; i++) {
		if (i == 12) continue;
		memcpy(p,v[0],24);
		p[i] ^= 1;
		REQUIRE(!power_request(&s,&idle,p,24,0));
	}
	REQUIRE(!s.answered && !*calls);
}
