/* SPDX-License-Identifier: BSD-3-Clause */
#include "vendor.h"
#include "capwap.h"
#include <string.h>

size_t vendor_element(uint8_t *out, size_t capacity, uint32_t pen, uint16_t id,
                      const uint8_t *data, size_t size)
{
	if (!out || !data || !pen || !id || !size || size > PACKET_MAX || capacity < size + VENDOR_HEADER)
		return 0;
	uint8_t header[] = {
		0, VENDOR, (uint8_t)((size + VENDOR_HEADER - ELEMENT_HEADER) >> 8),
		(uint8_t)(size + VENDOR_HEADER - ELEMENT_HEADER),
		(uint8_t)(pen >> 24), (uint8_t)(pen >> 16), (uint8_t)(pen >> 8), (uint8_t)pen,
		(uint8_t)(id >> 8), (uint8_t)id
	};
	memcpy(out, header, sizeof header);
	memcpy(out + sizeof header, data, size);
	return sizeof header + size;
}

unsigned vendor_id(unsigned type, const uint8_t *value, size_t size)
{
	static const uint8_t pen[] = {
		(uint8_t)(JISR_PEN >> 24), (uint8_t)(JISR_PEN >> 16),
		(uint8_t)(JISR_PEN >> 8), (uint8_t)JISR_PEN
	};
	if (type != VENDOR || size < 7 || memcmp(value, pen, sizeof pen)) return 0;
	return value[4] * 256u + value[5];
}
