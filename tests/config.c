// SPDX-License-Identifier: BSD-3-Clause
#include "../src/config.h"
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) exit(__LINE__); } while (0)
static int calls, fail_confirm;
int manage(struct transaction *t, unsigned op)
{
	CHECK(t->target.band || (!strcmp(t->target.ssid, "Lab AP") && t->target.mask == 3 && op <= 4));
	calls++;
	return fail_confirm && op == 3;
}
static struct transaction t = {.capabilities = JSC1};
static int radio(unsigned id, unsigned op, unsigned phy, unsigned band, unsigned ch, unsigned power)
{
	unsigned char p[] = {0,16,[11]=7,42,0,20,0,255,4,0,13,'J','R','C','1',
		0,0,0,id,op,phy,band,ch,power};
	unsigned char response[] = {0,16,[11]=8,42,0,18,0,255,4,0,11,'J','R','C','1',
		0,0,0,id,op,phy,0};
	int n = config_request(&t,p,sizeof p,100);
	if (!n) return -1;
	CHECK(n==31 && !memcmp(p,response,30));
	return p[30];
}
static int send_op(unsigned id, unsigned op, unsigned now)
{
	unsigned char p[] = {0,16,[11]=7,42,0,24,0,255,3,0,17,'J','S','C','1',
		0,0,0,id,op,3,6,'L','a','b',' ','A','P'};
	CHECK(config_request(&t,p,sizeof p,now)==31);
	CHECK(p[11]==8 && p[12]==42 && p[14]==18 && p[19]==11 && p[27]==id && p[28]==op);
	return p[30];
}
int main(void)
{
	unsigned char offer[]={0,16,[16]=255,3,0,4,'J','S','C','1',255,3,0,4,'J','S','C','1'};
	CHECK(!config_offer(offer,16) && config_offer(offer,24) && !config_offer(offer,32));
	CHECK(send_op(1,2,0)==2 && !calls);
	CHECK(!send_op(1,1,0) && !send_op(1,2,1) && !send_op(1,2,2) && calls==2);
	CHECK(send_op(2,1,3)==3 && !send_op(1,3,4) && !send_op(1,3,5) && calls==3);
	CHECK(send_op(1,2,6)==2 && !send_op(2,1,7) && !send_op(2,2,8));
	CHECK(send_op(2,3,120008)==5 && !send_op(3,1,120010));
	CHECK(!send_op(3,2,120011) && !send_op(3,4,120012) && send_op(3,3,120013)==2);
	t = (struct transaction){.capabilities=JSC1};
	CHECK(radio(1,1,0,2,6,15)==-1);
	unsigned char both[40]={0,16,[16]=255,3,0,4,'J','S','C','1',255,4,0,4,'J','R','C','1'};
	memcpy(both+32,both+24,8);
	CHECK(config_offer(both,40)==JSC1);
	both[29]='X';
	CHECK(config_offer(both,32)==JSC1);
	both[29]='R';
	CHECK(!config_offer(both+8,24));
	t.capabilities=config_offer(both,32);
	CHECK(!radio(1,1,0,2,6,15) && send_op(1,2,100)==2);
	CHECK(radio(1,2,1,2,6,15)==2 && radio(1,2,0,2,1,15)==2 && radio(1,2,0,2,6,14)==2);
	CHECK(!radio(1,2,0,2,6,15) && send_op(2,1,101)==3);
	int before=calls;
	CHECK(!radio(1,2,0,2,6,15) && calls==before && !radio(1,4,0,2,6,15));
	CHECK(radio(2,1,2,5,36,0)==1 && radio(2,1,1,5,6,0)==1 && radio(2,1,0,2,36,0)==1);
	CHECK(radio(2,1,1,5,0,0)==1 && radio(2,1,1,5,0,21)==1 && radio(2,1,1,3,0,1)==1);
	CHECK(!radio(2,1,1,5,0,12) && !radio(3,1,1,5,44,0));
	CHECK(!radio(4,1,1,5,0,10) && !radio(4,2,1,5,0,10));
	fail_confirm=1;
	CHECK(radio(4,3,1,5,0,10)==4);
}
