// SPDX-License-Identifier: BSD-3-Clause
#include "../src/discovery.h"
#include "../src/hardware.h"
#include <string.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
struct hardware hw;
static int calls;
void collect(struct radio radios[2])
{
	calls++;
	memset(radios, 0, 2 * sizeof *radios);
}

static void negotiate(void)
{
	unsigned char packet[268], saved[268];
	unsigned char resp[64] = {0,16,[11]=6,9,0,23,0,0,12,0,2,0,15,
		255,1,0,4,'J','S','R','1',255,2,0,2,0,224};
	unsigned interval;
	struct ac_name ac = {0};
	CHECK(progress_response(resp,36,5,9,&interval,&ac.metrics) && ac.metrics == JSR_FULL);
	CHECK(progress_request(packet,13,9,&ac) == 244);
	memcpy(saved,packet,244);
	CHECK(progress_request(packet,13,9,&ac) == 244 && !memcmp(saved,packet,244) && calls == 1);
	memcpy(resp+36,"\xff\x05\0\4JRT1",8);
	resp[14]=31;
	CHECK(progress_response(resp,44,5,9,&interval,&ac.metrics) && ac.metrics==JSR_DRIVER);
	size_t n=progress_request(packet,11,10,&ac);
	CHECK(!memcmp(packet+n-8,resp+36,8));
	CHECK(progress_request(saved,13,11,&ac)==268);
	CHECK(progress_request(packet,13,11,&ac)==268 && !memcmp(saved,packet,268) && calls==2);
	memcpy(resp+44,resp+36,8);
	resp[14]=39;
	CHECK(progress_response(resp,52,5,9,&interval,&ac.metrics) && ac.metrics==JSR_FULL);
	progress_request(packet,5,12,&ac);
	CHECK(!ac.metrics && !ac.sampler.size);
	memcpy(resp+36,resp+30,6);
	resp[14] = 29;
	CHECK(progress_response(resp,42,5,9,&interval,&ac.metrics) && ac.metrics == JSR_SHORT);
	resp[14] = 23;
	resp[35] = 225;
	CHECK(progress_response(resp,36,5,9,&interval,&ac.metrics) && ac.metrics == JSR_SHORT);
	resp[35] = 224;
	resp[26] = 'X';
	CHECK(progress_response(resp,36,5,9,&interval,&ac.metrics) && !ac.metrics);
	CHECK(progress_request(packet,13,10,&ac) == 16);
	resp[26] = 'J';
	resp[14] = 17;
	CHECK(progress_response(resp,30,5,9,&interval,&ac.metrics) && ac.metrics == JSR_SHORT);
	CHECK(progress_request(packet,13,11,&ac) == 40 && packet[14] == 27 && packet[19] == 20);
}

static void fixture(int idle)
{
	struct snapshot now = {.ms=16000, .memory=65536, .has_uptime=1};
	now.phy[0] = (struct radio){.health=UP, .n=1, .channel=1, .freq=2412,
		.has_busy=1, .active=1000, .bss={{.index=8}}};
	now.phy[1] = (struct radio){.health=UP, .n=1, .channel=36, .freq=5180, .bss={{.index=9}}};
	now.uptime = 42;
	strcpy(now.release,"SNAPSHOT");
	if (!idle) {
		now.uptime=123456; now.has_cpu=1; now.total=1000; now.idle=877;
		now.available=32768; now.speed=100;
		strcpy(now.release,"24.10.2");
		now.phy[0] = (struct radio){.health=UP,.channel=36,.freq=5180,.noise=-104,
			.n=1,.bss={{.index=13,.clients=7}},.clients=7,.tracked=7,.samples=7,
			.sum=-315,.weakest=-61,.has_busy=1,.active=1000,.busy=212};
		now.phy[1] = (struct radio){.health=UP,.channel=6,.freq=2437,.noise=-90,
			.n=2,.bss={{.index=15},{.index=14,.clients=11}},.clients=11,.tracked=11,
			.samples=10,.sum=-570,.weakest=-74,.has_busy=1,.active=1000,.busy=331};
	}
	struct snapshot old = now;
	old.ms=1000; old.total=old.idle=0;
	for (unsigned i=0; i<2; i++) {
		old.phy[i].active=old.phy[i].busy=0;
		for (unsigned j=0; j<now.phy[i].tracked; j++) {
			struct association a = {.valid=15,.index=13+i,.mac={2,0,0,0,0,j}};
			old.phy[i].assoc[j]=a;
			a.seconds=15;
			now.phy[i].assoc[j]=a;
		}
	}
	if (idle) old.phy[1].channel=44;
	else {
		now.phy[0].assoc[0].counters[0]=4671248;
		now.phy[0].assoc[0].counters[1]=17857733;
		now.phy[0].assoc[0].counters[2]=16;
		now.phy[1].assoc[0].counters[0]=3855;
		now.phy[1].assoc[0].counters[1]=16528;
	}
	struct ac_name ac = {.metrics=JSR_FULL};
	unsigned char packet[268], *out=ac.sampler.cached;
	jsr_encode(out,&now,&old);
	ac.sampler.seq=42+idle;
	ac.sampler.size=224;
	CHECK(progress_request(packet,13,42+idle,&ac)==244);
	FILE *file=fopen(idle?"jsr1-idle.hex":"jsr1-qanat.hex","r");
	CHECK(file);
	unsigned v;
	for (unsigned i=0; i<244; i++) {
		CHECK(fscanf(file,"%2x",&v)==1);
		if (packet[i]!=v) fprintf(stderr,"offset %u: got %02x expected %02x\n",i,packet[i],v);
		CHECK(packet[i]==v);
	}
	CHECK(fscanf(file,"%2x",&v)==EOF);
	fclose(file);
	ac.metrics=JSR_DRIVER;
	ac.sampler.last=now;
	for (int trial=0;trial<=idle;trial++) {
		struct radio *r=ac.sampler.last.phy;
		if (!trial) {
			r[0].has_caps=idle; r[0].caps=1;
			r[1].has_caps=1; r[1].caps=idle?3:0;
			r[0].bss[0].width=idle?20:40;
			r[0].bss[0].has_power=1;
			r[0].bss[0].power=idle?2000:-125;
			r[1].bss[0].width=idle?80:0;
			r[1].bss[0].power=idle?1500:0;
			r[1].bss[0].has_power=r[1].bss[1].has_power=1;
		} else ac.sampler.last=now;
		CHECK(progress_request(packet,13,42+idle,&ac)==268);
		file=fopen(trial?"jrt1-unknown.hex":idle?"jrt1-idle.hex":"jrt1-qanat.hex","r");
		CHECK(file);
		for (unsigned i=0;i<268;i++) CHECK(fscanf(file,"%2x",&v)==1 && packet[i]==v);
		CHECK(fscanf(file,"%2x",&v)==EOF);
		fclose(file);
	}
	if (idle) return;
	struct snapshot first={0};
	jsr_encode(out,&now,&first);
	CHECK(out[73]==131 && out[21]==29);
	now.phy[0].assoc[0].valid &= ~1u;
	jsr_encode(out,&now,&old);
	CHECK(out[73]==247 && !memcmp(out+80,"\0\0\0\0",4));
	old.phy[0].assoc[0].counters[1]=20000000;
	jsr_encode(out,&now,&old);
	CHECK(out[73]==231);
	now.phy[0].assoc[0].mac[0]=4;
	jsr_encode(out,&now,&old);
	CHECK(out[73]==135);
	now.phy[0].bss[0].index=10;
	jsr_encode(out,&now,&old);
	CHECK(out[73]==131);
	now.phy[0].bss[0].index=14;
	jsr_encode(out,&now,&old);
	CHECK(!(out[73]&128) && !(out[149]&128));
	now.ms=21001;
	jsr_encode(out,&now,&old);
	CHECK(!(out[149]&124) && !out[152] && !out[153] && !(out[21]&2));
}

int main(void)
{
	negotiate();
	fixture(0);
	fixture(1);
}
