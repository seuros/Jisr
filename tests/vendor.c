/* SPDX-License-Identifier: BSD-3-Clause */
#include "../src/vendor.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed: %s\n", #x); return 1; } } while (0)

int main(int argc, char **argv)
{
	CHECK(argc == 2);
	FILE *vectors = fopen(argv[1], "r");
	CHECK(vectors);
	uint8_t data[2049] = {0}, buf[2058] = {0};
	const uint32_t pen = JISR_PEN;
	CHECK(!vendor_element(buf, sizeof buf, pen, 3, data, 0));
	CHECK(!vendor_element(buf, sizeof buf, pen, 3, data, 2049));
	CHECK(!vendor_element(buf, 2057, pen, 3, data, 2048));
	CHECK(!vendor_element(buf, sizeof buf, 0, 3, data, 1));
	CHECK(!vendor_element(buf, sizeof buf, pen, 0, data, 1));
	CHECK(vendor_element(buf, 11, pen, 3, data, 1) == 11);
	CHECK(vendor_element(buf, sizeof buf, pen, 3, data, 2048) == sizeof buf);
	CHECK(buf[2] == 8 && buf[3] == 6);
	for (int failed = 0; failed <= 1; failed++) {
		uint8_t packet[45] = { [1]=16, [11]=8, [12]=42, [17]=33, [19]=4 };
		uint8_t ack[] = {'J','S','C','1',0,0,0,1,1,3,failed ? 4 : 0};
		packet[23] = failed ? 12 : 0;
		size_t n = vendor_element(packet + 24, sizeof packet - 24, pen, 3, ack, sizeof ack);
		CHECK(n == sizeof packet - 24);
		packet[14] = (uint8_t)(24 + n - 13);
		for (size_t i = 0; i < sizeof packet; i++) {
			unsigned byte;
			CHECK(fscanf(vectors, "%2x", &byte) == 1 && packet[i] == byte);
		}
	}
	CHECK(vendor_element(buf, sizeof buf, pen, ID_JST1, data, 1) == 11);
	CHECK(vendor_id(VENDOR, buf + 4, 7) == ID_JST1 && !vendor_id(0xff06, buf + 4, 7));
	CHECK(!vendor_id(VENDOR, buf + 4, 6));
	for (int i = 4; i < 8; i++) {
		buf[i] ^= 1;
		CHECK(!vendor_id(VENDOR, buf + 4, 7));
		buf[i] ^= 1;
	}
	char extra;
	CHECK(fscanf(vectors, " %c", &extra) == EOF && !ferror(vectors));
	return fclose(vectors) != 0;
}
