// SPDX-License-Identifier: BSD-3-Clause
#include "discovery.h"
#include "config.h"
#include "hardware.h"
#include "metrics.h"
#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static unsigned read16(const unsigned char *p)
{
	return p[0] * 256u + p[1];
}

static void write16(unsigned char *p, size_t n)
{
	p[0] = n >> 8;
	p[1] = n & 255;
}

static unsigned char *element(unsigned char *p, unsigned type,
			      const void *value, size_t size)
{
	write16(p, type);
	write16(p + 2, size);
	memcpy(p + 4, value, size);
	return p + 4 + size;
}

static unsigned char *version(unsigned char *p, unsigned type, const char *text)
{
	memset(p, 0, 4); /* standard version namespace */
	return element(p + 4, type, text, strlen(text));
}

/* Both callers provide 2048 bytes. Hostname <= 63, serial <= 32. */
static size_t request(unsigned char buf[static 2048], unsigned char seq,
		      const char *serial, const unsigned char *id, const void *ipv4)
{
	unsigned char *p = buf + 16;
	memcpy(buf, (unsigned char[]){0,16,0,0,0,0,0,0,0,0,0,1,seq,0,0,0}, 16);
	if (id) {
		buf[11] = 3;
		p = element(p, 28, "unknown", 7);
		p = element(p, 45, hw.hostname, strlen(hw.hostname));
		p = element(p, 35, id, 16);
		p = element(p, 53, "\0", 1);
		p = element(p, 30, ipv4, 4);
	} else {
		p = element(p, 20, "\x01", 1); /* configured AC */
	}

	unsigned char *board = p;
	write16(p, 38);
	memset(p + 4, 0, 4); /* unspecified vendor */
	p = element(p + 8, 0, hw.model, strlen(hw.model));
	p = element(p, 1, serial, strlen(serial));
	write16(board + 2, p - board - 4);

	unsigned char *desc = p;
	write16(p, 39);
	/* two radios, one binding (IEEE 802.11), CCMP */
	memcpy(p + 4, (unsigned char[]){2,2,1,1,0,8}, 6);
	p = version(p + 10, 0, hw.revision);
	p = version(p, 1, "Jisr " JISR_VERSION);
	p = version(p, 2, "unknown");
	write16(desc + 2, p - desc - 4);
	p = element(p, 41, "\x02", 1); /* local bridging only */
	p = element(p, 44, "\0", 1);   /* local MAC */
	for (unsigned char i = 0; i < 2; i++)
		p = element(p, 1048, (unsigned char[]){i + 1, 0, 0, 0, hw.radio[i]}, 5);
	write16(buf + 13, p - buf - 13);
	return p - buf;
}

size_t join_request(unsigned char *buf, const char *serial, const unsigned char *id,
		    const void *ipv4)
{
	return request(buf, id[0], serial, id, ipv4);
}

static int header(const unsigned char *p, size_t n, unsigned type, unsigned char seq)
{
	return n >= 16 && !memcmp(p, (unsigned char[]){0,16,0,0,0,0,0,0,0,0,0}, 11)
		&& p[11] == type && p[12] == seq && read16(p + 13) == n - 13 && !p[15];
}

static void driver_record(unsigned char *p, const struct radio *r, unsigned id)
{
	memset(p,0,8);
	p[0]=id;
	int low = r->freq >= 2412 && r->freq <= 2484 && r->channel <= 14;
	if (!r->channel || (!low && !(r->freq >= 5000 && r->freq < 5900 && r->channel > 14))) return;
	if (r->has_caps) { p[1]=4; p[6]=r->caps & 3; }
	if (!r->n) return;
	int power=r->bss[0].power, valid=power >= -10000 && power <= 10000;
	unsigned width=r->bss[0].width;
	for (unsigned i=0; i<r->n; i++) {
		const struct bss *b=&r->bss[i];
		if (!b->has_power || b->power!=power) valid=0;
		if (b->width!=width) width=0;
	}
	if (valid) { p[1]|=1; write16(p+2,(uint16_t)power); }
	if (width==20 || width==40 || (!low && (width==80 || width==160))) {
		p[1]|=2;
		write16(p+4,width);
	}
}

size_t progress_request(unsigned char *buf, unsigned type, unsigned char seq,
			    struct ac_name *ac)
{
	memset(buf, 0, 16);
	buf[1] = 16;
	buf[11] = type;
	buf[12] = seq;
	unsigned char *p = buf + 16;
	if (type == 5) {
		memset(&ac->sampler,0,sizeof ac->sampler);
		ac->metrics=ac->config=ac->clients=0;
		p = element(p, 4, ac->bytes, ac->length);
		p = element(p, 36, "\0\x78", 2);
		p = element(p, 48, (unsigned char[15]){0}, 15);
		for (unsigned char i = 1; i <= 2; i++)
			p = element(p, 31, (unsigned char[]){i, 1}, 2);
	} else if (type == 11) {
		p = element(p, 33, (unsigned char[4]){0}, 4);
		for (unsigned char i = 1; i <= 2; i++)
			p = element(p, 32, (unsigned char[]){i, 1, 0}, 3);
		if (ac->config & JSC1) {
			p = element(p, 0xff03, "JSC1", 4);
			if (ac->config & JRC1) p = element(p, 0xff04, "JRC1", 4);
		}
		if (ac->metrics == JSR_DRIVER) p = element(p,0xff05,"JRT1",4);
		if (ac->clients) p = element(p,0xff06,"JST1",4);
	} else if (type == 13 && ac->metrics) {
		struct sampler *s = &ac->sampler;
		if (!s->size || s->seq != seq) {
			struct snapshot now = {0};
			collect(now.phy);
			if (ac->metrics >= JSR_FULL) sample_system(&now);
			jsr_encode(s->cached, &now, &s->last);
			s->last = now;
			s->size = ac->metrics >= JSR_FULL ? JSR_FULL : JSR_SHORT;
			s->seq = seq;
		}
		p = element(p, 0xff01, s->cached, s->size);
		if (ac->metrics == JSR_DRIVER && s->size == JSR_FULL) {
			unsigned char value[20]="JRT1";
			for (unsigned i=0;i<2;i++) driver_record(value+4+8*i,&s->last.phy[i],i);
			p=element(p,0xff05,value,sizeof value);
		}
	}
	write16(buf + 13, p - buf - 13);
	return p - buf;
}

int progress_response(const unsigned char *p, size_t n, unsigned type, unsigned char seq,
		      unsigned *interval, int *metrics)
{
	if (!header(p, n, type + 1, seq))
		return 0;
	unsigned timers = 0, magic = 0, hints = 0, full = 0;
	unsigned bases=0, offers=0, driver=0;
	const unsigned char *end = p + n;
	for (p += 16; p < end;) {
		if (end - p < 4) return 0;
		unsigned tag = read16(p), len = read16(p + 2);
		p += 4;
		if (end - p < len) return 0;
		if (type == 5 && tag == 0xff01) bases++;
		if (type == 5 && tag == 0xff05) {
			offers++;
			driver = len==4 && !memcmp(p,"JRT1",4);
		}
		if (type == 5 && tag == 0xff01 && len == 4 && !memcmp(p, "JSR1", 4))
			magic++;
		if (type == 5 && tag == 0xff02) {
			hints++;
			full = len == 2 && read16(p) == JSR_FULL;
		}
		if (tag == 33 && (len != 4 || read16(p) || read16(p + 2)))
			return 0;
		if (tag == 12 && type == 5) {
			if (timers || len != 2 || !p[1]) return 0;
			timers = p[1];
		}
		p += len;
	}
	if (type == 5) {
		if (!timers) return 0;
		*metrics = !magic ? 0 : magic == 1 && hints == 1 && full ? JSR_FULL : JSR_SHORT;
		if (*metrics==JSR_FULL && bases==1 && offers==1 && driver) *metrics=JSR_DRIVER;
		*interval = timers > 20 ? 20 : timers;
	}
	return 1;
}

int response(const unsigned char *p, size_t n, unsigned char seq, struct ac_name *joining)
{
	if (!header(p, n, joining ? 4 : 2, seq))
		return 0;
	const unsigned char *end = p + n;
	char name[513] = {0}, ip[INET_ADDRSTRLEN] = {0};
	int descriptor = 0, success = 0, ecn = 0, local = 0;
	for (p += 16; p < end;) {
		if (end - p < 4)
			return 0;
		unsigned type = read16(p), len = read16(p + 2);
		p += 4;
		if (end - p < len)
			return 0;
		switch (type) {
		case 33:
			if (success || len != 4 || memcmp(p, "\0\0\0\0", 4))
				return 0;
			success = 1;
			break;
		case 53:
			if (ecn || len != 1 || *p > 1)
				return 0;
			ecn = 1;
			break;
		case 30:
			if (local || len != 4)
				return 0;
			local = 1;
			break;
		case 1:
			if (descriptor || len < 12)
				return 0;
			descriptor = 1;
			break;
		case 4:
			if (name[0] || !len || len >= sizeof name)
				return 0;
			if (joining) {
				memcpy(joining->bytes, p, len);
				joining->length = len;
			}
			for (unsigned i = 0; i < len; i++)
				name[i] = p[i] >= 32 && p[i] < 127 ? p[i] : '?';
			break;
		case 10:
			if (len != 6)
				return 0;
			if (!ip[0])
				inet_ntop(AF_INET, p, ip, sizeof ip);
			break;
		}
		p += len;
	}
	if (!descriptor || !name[0] || !ip[0])
		return 0;
	if (joining && !(success && ecn && local))
		return 0;
	printf("%s: %s (%s)\n", joining ? "Authenticated Join accepted" :
	       "Unauthenticated controller", name, ip);
	return 1;
}

int discover(const char *address, const char *serial)
{
	struct sockaddr_in ac = {.sin_family = AF_INET, .sin_port = htons(5246)};
	if (inet_pton(AF_INET, address, &ac.sin_addr) != 1 ||
	    !ac.sin_addr.s_addr || ntohl(ac.sin_addr.s_addr) >= 0xe0000000u ||
	    !*serial || strlen(serial) > 32) {
		fputs("Expected a unicast IPv4 address and 1-32 byte serial\n", stderr);
		return 2;
	}
	unsigned char buf[2048], seq = (unsigned char)getpid();
	size_t len = request(buf, seq, serial, NULL, NULL);
	struct timeval timeout = {.tv_sec = 3};
	int fd = socket(AF_INET, SOCK_DGRAM, 0);
	int status = 1;
	if (fd < 0 || setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout)
	    || connect(fd, (struct sockaddr *)&ac, sizeof ac)
	    || send(fd, buf, len, 0) != (ssize_t)len) {
		perror("discovery");
	} else {
		ssize_t n = recv(fd, buf, sizeof buf, MSG_TRUNC);
		if (n < 0)
			perror("discovery response");
		else if ((size_t)n <= sizeof buf && response(buf, n, seq, 0))
			status = 0;
		else
			fputs("Invalid or unsupported discovery response\n", stderr);
	}
	if (fd >= 0)
		close(fd);
	return status;
}
