// SPDX-License-Identifier: BSD-3-Clause
#include "discovery.h"
#include "capwap.h"
#include "config.h"
#include "hardware.h"
#include "metrics.h"
#include "vendor.h"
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
	memcpy(p + ELEMENT_HEADER, value, size);
	return p + ELEMENT_HEADER + size;
}

static unsigned char *private(unsigned char *p, unsigned id, const void *value, size_t size)
{
	return p + vendor_element(p, size + VENDOR_HEADER, JISR_PEN, id, value, size);
}

static unsigned char *version(unsigned char *p, unsigned type, const char *text)
{
	memset(p, 0, 4); /* standard version namespace */
	return element(p + 4, type, text, strlen(text));
}

/* Hostname <= 63, serial <= SERIAL_MAX: always fits. */
static size_t request(unsigned char buf[static PACKET_MAX], unsigned char seq,
		      const char *serial, const unsigned char *id, const void *ipv4)
{
	unsigned char *p = buf + MSG_ELEMENTS;
	memcpy(buf, (unsigned char[]){0,16,0,0,0,0,0,0,0,0,0,DISCOVERY_REQUEST,seq,0,0,0}, MSG_ELEMENTS);
	if (id) {
		buf[MSG_TYPE] = JOIN_REQUEST;
		p = element(p, LOCATION_DATA, "unknown", 7);
		p = element(p, WTP_NAME, hw.hostname, strlen(hw.hostname));
		p = element(p, SESSION_ID, id, SESSION_ID_SIZE);
		p = element(p, ECN_SUPPORT, "\0", 1);
		p = element(p, LOCAL_IPV4, ipv4, 4);
	} else {
		p = element(p, DISCOVERY_TYPE, "\x01", 1); /* configured AC */
	}

	unsigned char *board = p;
	write16(p, WTP_BOARD_DATA);
	memset(p + 4, 0, 4); /* unspecified vendor */
	p = element(p + 8, 0, hw.model, strlen(hw.model));
	p = element(p, 1, serial, strlen(serial));
	write16(board + 2, p - board - ELEMENT_HEADER);

	unsigned char *desc = p;
	write16(p, WTP_DESCRIPTOR);
	/* two radios, one binding (IEEE 802.11), CCMP */
	memcpy(p + 4, (unsigned char[]){2,2,1,1,0,8}, 6);
	p = version(p + 10, 0, hw.revision);
	p = version(p, 1, "Jisr " JISR_VERSION);
	p = version(p, 2, "unknown");
	write16(desc + 2, p - desc - ELEMENT_HEADER);
	p = element(p, WTP_TUNNEL_MODE, "\x02", 1); /* local bridging only */
	p = element(p, WTP_MAC_TYPE, "\0", 1);   /* local MAC */
	for (unsigned char i = 0; i < RADIOS; i++)
		p = element(p, WTP_RADIO_INFO, (unsigned char[]){i + 1, 0, 0, 0, hw.radio[i]}, 5);
	write16(buf + MSG_LENGTH, p - buf - MSG_LENGTH);
	return p - buf;
}

size_t join_request(unsigned char *buf, const char *serial, const unsigned char *id,
		    const void *ipv4)
{
	return request(buf, id[0], serial, id, ipv4);
}

static int header(const unsigned char *p, size_t n, unsigned type, unsigned char seq)
{
	return n >= MSG_ELEMENTS && !memcmp(p, (unsigned char[]){0,16,0,0,0,0,0,0,0,0,0}, MSG_TYPE)
		&& p[MSG_TYPE] == type && p[MSG_SEQ] == seq
		&& read16(p + MSG_LENGTH) == n - MSG_LENGTH && !p[MSG_FLAGS];
}

/* JRT1 flags: which fields of a radio record are valid. */
enum { DRIVER_POWER = 1, DRIVER_WIDTH = 2, DRIVER_CAPS = 4, DRIVER_RECORD = 8 };
enum { POWER_LIMIT = 10000 }; /* hundredths of a dBm */

static void driver_record(unsigned char *p, const struct radio *r, unsigned id)
{
	memset(p,0,DRIVER_RECORD);
	p[0]=id;
	unsigned band = radio_band(r);
	if (!r->channel || !band) return;
	if (r->has_caps) { p[1]=DRIVER_CAPS; p[6]=r->caps & (CAP_HT40 | CAP_VHT); }
	if (!r->n) return;
	int power=r->bss[0].power, valid=power >= -POWER_LIMIT && power <= POWER_LIMIT;
	unsigned width=r->bss[0].width;
	for (unsigned i=0; i<r->n; i++) {
		const struct bss *b=&r->bss[i];
		if (!b->has_power || b->power!=power) valid=0;
		if (b->width!=width) width=0;
	}
	if (valid) { p[1]|=DRIVER_POWER; write16(p+2,(uint16_t)power); }
	if (width==20 || width==40 || (band==5 && (width==80 || width==160))) {
		p[1]|=DRIVER_WIDTH;
		write16(p+4,width);
	}
}

size_t progress_request(unsigned char *buf, unsigned type, unsigned char seq,
			    struct ac_name *ac)
{
	memset(buf, 0, MSG_ELEMENTS);
	buf[1] = 16;
	buf[MSG_TYPE] = type;
	buf[MSG_SEQ] = seq;
	unsigned char *p = buf + MSG_ELEMENTS;
	if (type == CONFIG_STATUS_REQUEST) {
		memset(&ac->sampler,0,sizeof ac->sampler);
		ac->metrics=ac->config=ac->clients=0;
		p = element(p, AC_NAME, ac->bytes, ac->length);
		p = element(p, STATISTICS_TIMER, "\0\x78", 2);
		p = element(p, WTP_REBOOT_STATS, (unsigned char[15]){0}, 15);
		for (unsigned char i = 1; i <= RADIOS; i++)
			p = element(p, RADIO_ADMIN_STATE, (unsigned char[]){i, 1}, 2);
	} else if (type == CHANGE_STATE_REQUEST) {
		p = element(p, RESULT_CODE, (unsigned char[4]){0}, 4);
		for (unsigned char i = 1; i <= RADIOS; i++)
			p = element(p, RADIO_OPER_STATE, (unsigned char[]){i, 1, 0}, 3);
		if (ac->config & CAN_SSID) {
			p = private(p, ID_JSC1, "JSC1", 4);
			if (ac->config & CAN_RADIO) p = private(p, ID_JRC2, "JRC2", 4);
		}
		if (ac->metrics == JSR_DRIVER) p = private(p, ID_JRT1, "JRT1", 4);
		if (ac->clients) p = private(p, ID_JST1, "JST1", 4);
	} else if (type == ECHO_REQUEST && ac->metrics) {
		struct sampler *s = &ac->sampler;
		if (!s->size || s->seq != seq) {
			struct snapshot now = {0};
			collect(now.phy);
			sample_system(&now);
			jsr_encode(s->cached, &now, &s->last);
			s->last = now;
			s->size = JSR_FULL;
			s->seq = seq;
		}
		p = private(p, ID_JSR1, s->cached, s->size);
		if (ac->metrics == JSR_DRIVER) {
			unsigned char value[4+RADIOS*DRIVER_RECORD]="JRT1";
			for (unsigned i=0;i<RADIOS;i++) driver_record(value+4+DRIVER_RECORD*i,&s->last.phy[i],i);
			p = private(p, ID_JRT1, value, sizeof value);
		}
	}
	write16(buf + MSG_LENGTH, p - buf - MSG_LENGTH);
	return p - buf;
}

enum { ECHO_MAX_SECONDS = 20 };

int progress_response(const unsigned char *p, size_t n, unsigned type, unsigned char seq,
		      unsigned *interval, int *metrics)
{
	if (!header(p, n, type + 1, seq))
		return 0;
	unsigned timers = 0, magic = 0;
	unsigned bases=0, offers=0, driver=0;
	const unsigned char *end = p + n;
	for (p += MSG_ELEMENTS; p < end;) {
		if (end - p < ELEMENT_HEADER) return 0;
		unsigned tag = read16(p), len = read16(p + 2);
		p += ELEMENT_HEADER;
		if (end - p < len) return 0;
		unsigned id = type == CONFIG_STATUS_REQUEST ? vendor_id(tag, p, len) : 0;
		if (id == ID_JSR1) {
			bases++;
			magic = len == OFFER_SIZE && !memcmp(p + 6, "JSR1", 4);
		} else if (id == ID_JRT1) {
			offers++;
			driver = len == OFFER_SIZE && !memcmp(p + 6, "JRT1", 4);
		}
		if (tag == RESULT_CODE && (len != 4 || read16(p) || read16(p + 2)))
			return 0;
		if (tag == CAPWAP_TIMERS && type == CONFIG_STATUS_REQUEST) {
			if (timers || len != 2 || !p[1]) return 0;
			timers = p[1];
		}
		p += len;
	}
	if (type == CONFIG_STATUS_REQUEST) {
		if (!timers) return 0;
		*metrics = bases == 1 && magic ? JSR_FULL : 0;
		if (*metrics && offers == 1 && driver) *metrics = JSR_DRIVER;
		*interval = timers > ECHO_MAX_SECONDS ? ECHO_MAX_SECONDS : timers;
	}
	return 1;
}

int response(const unsigned char *p, size_t n, unsigned char seq, struct ac_name *joining)
{
	if (!header(p, n, (joining ? JOIN_REQUEST : DISCOVERY_REQUEST) + 1, seq))
		return 0;
	const unsigned char *end = p + n;
	char name[513] = {0}, ip[INET_ADDRSTRLEN] = {0};
	int descriptor = 0, success = 0, ecn = 0, local = 0;
	for (p += MSG_ELEMENTS; p < end;) {
		if (end - p < ELEMENT_HEADER)
			return 0;
		unsigned type = read16(p), len = read16(p + 2);
		p += ELEMENT_HEADER;
		if (end - p < len)
			return 0;
		switch (type) {
		case RESULT_CODE:
			if (success || len != 4 || memcmp(p, "\0\0\0\0", 4))
				return 0;
			success = 1;
			break;
		case ECN_SUPPORT:
			if (ecn || len != 1 || *p > 1)
				return 0;
			ecn = 1;
			break;
		case LOCAL_IPV4:
			if (local || len != 4)
				return 0;
			local = 1;
			break;
		case AC_DESCRIPTOR:
			if (descriptor || len < 12)
				return 0;
			descriptor = 1;
			break;
		case AC_NAME:
			if (name[0] || !len || len >= sizeof name)
				return 0;
			if (joining) {
				memcpy(joining->bytes, p, len);
				joining->length = len;
			}
			for (unsigned i = 0; i < len; i++)
				name[i] = p[i] >= 32 && p[i] < 127 ? p[i] : '?';
			break;
		case CONTROL_IPV4:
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
	struct sockaddr_in ac = {.sin_family = AF_INET, .sin_port = htons(CONTROL_PORT)};
	if (inet_pton(AF_INET, address, &ac.sin_addr) != 1 ||
	    !ac.sin_addr.s_addr || ntohl(ac.sin_addr.s_addr) >= INADDR_UNSPEC_GROUP ||
	    !*serial || strlen(serial) > SERIAL_MAX) {
		fputs("Expected a unicast IPv4 address and 1-32 byte serial\n", stderr);
		return 2;
	}
	unsigned char buf[PACKET_MAX], seq = (unsigned char)getpid();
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
