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
static struct transaction t = {.capabilities = CAN_SSID};
static int tune(unsigned id, unsigned op, unsigned phy, unsigned band, unsigned ch, unsigned width, unsigned power)
{
	unsigned char p[] = {0,16,[11]=7,42,0,27,0,0,37,0,20,0,1,10,221,0,8,'J','R','C','2',
		0,0,0,id,op,phy,band,ch,width,power, [CONFIG_REPLY-1]=0};
	unsigned char response[] = {0,16,[11]=8,42,0,32,0,0,33,0,4,0,0,0,0,
		0,37,0,17,0,1,10,221,0,8,'J','R','C','2',
		0,0,0,id,op,phy,0};
	int n = config_request(&t,p,40,100);
	if (!n) return -1;
	response[23] = p[44] ? 12 : 0;
	CHECK(n==CONFIG_REPLY && sizeof response==CONFIG_REPLY && !memcmp(p,response,44));
	return p[44];
}
static int radio(unsigned id, unsigned op, unsigned phy, unsigned band, unsigned ch, unsigned power)
{
	return tune(id,op,phy,band,ch,0,power);
}
static int send_op(unsigned id, unsigned op, unsigned now)
{
	unsigned char p[] = {0,16,[11]=7,42,0,30,0,0,37,0,23,0,1,10,221,0,3,'J','S','C','1',
		0,0,0,id,op,3,6,'L','a','b',' ','A','P', [CONFIG_REPLY-1]=0};
	CHECK(config_request(&t,p,43,now)==CONFIG_REPLY);
	CHECK(p[11]==8 && p[12]==42 && p[14]==32 && p[17]==33 && p[23]==(p[44]?12:0) && p[41]==id && p[42]==op);
	return p[44];
}
int main(void)
{
	unsigned char offer[]={0,16,[16]=0,37,0,10,0,1,10,221,0,3,'J','S','C','1',
		0,37,0,10,0,1,10,221,0,3,'J','S','C','1'};
	CHECK(!config_offer(offer,16) && config_offer(offer,30) && !config_offer(offer,44));
	CHECK(send_op(1,2,0)==2 && !calls);
	CHECK(!send_op(1,1,0) && !send_op(1,2,1) && !send_op(1,2,2) && calls==2);
	CHECK(send_op(2,1,3)==3 && !send_op(1,3,4) && !send_op(1,3,5) && calls==3);
	CHECK(send_op(1,2,6)==2 && !send_op(2,1,7) && !send_op(2,2,8));
	CHECK(send_op(2,3,120008)==5 && !send_op(3,1,120010));
	CHECK(!send_op(3,2,120011) && !send_op(3,4,120012) && send_op(3,3,120013)==2);
	t = (struct transaction){.capabilities=CAN_SSID};
	CHECK(radio(1,1,0,2,6,15)==-1);
	unsigned char both[58]={0,16,[16]=0,37,0,10,0,1,10,221,0,3,'J','S','C','1',
		0,37,0,10,0,1,10,221,0,8,'J','R','C','2'};
	memcpy(both+44,both+30,14);
	CHECK(config_offer(both,58)==CAN_SSID);
	both[41]='X';
	CHECK(config_offer(both,44)==CAN_SSID);
	both[41]='R';
	CHECK(!config_offer(both+14,30));
	t.capabilities=config_offer(both,44);
	CHECK(!radio(1,1,0,2,6,15) && send_op(1,2,100)==2);
	CHECK(radio(1,2,1,2,6,15)==2 && radio(1,2,0,2,1,15)==2 && radio(1,2,0,2,6,14)==2);
	CHECK(!radio(1,2,0,2,6,15) && send_op(2,1,101)==3);
	int before=calls;
	CHECK(!radio(1,2,0,2,6,15) && calls==before && !radio(1,4,0,2,6,15));
	CHECK(radio(2,1,2,5,36,0)==1 && radio(2,1,1,5,6,0)==1 && radio(2,1,0,2,36,0)==1);
	CHECK(radio(2,1,1,5,0,0)==1 && radio(2,1,1,5,0,21)==1 && radio(2,1,1,3,0,1)==1);
	CHECK(!radio(2,1,1,5,0,12) && !radio(3,1,1,5,44,0));
	CHECK(tune(4,1,0,2,0,20,0)==1 && tune(4,1,1,5,0,30,0)==1 && tune(4,1,1,5,0,160,0)==1);
	CHECK(!tune(4,1,1,5,0,80,0) && tune(4,2,1,5,0,40,0)==2 && !tune(4,2,1,5,0,80,0) && !tune(4,4,1,5,0,80,0));
	CHECK(!radio(5,1,1,5,0,10) && !radio(5,2,1,5,0,10));
	fail_confirm=1;
	CHECK(radio(5,3,1,5,0,10)==4);
}
