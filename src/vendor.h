/* SPDX-License-Identifier: BSD-3-Clause */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* IANA Private Enterprise Number and its element IDs. IDs are never reused;
 * the registry is docs/identifiers.md in Manara. */
enum { VENDOR = 37, JISR_PEN = 68317 };
/* Element header, enterprise number and ID precede our data. */
enum { VENDOR_HEADER = 10 };
/* Value of an element that offers a feature by its four-letter name alone. */
enum { OFFER_SIZE = 10 };
enum { ID_JSR1 = 1, ID_JSC1 = 3, ID_JRT1 = 5, ID_JST1 = 6, ID_JRC2 = 8 };

/* Our element ID, or zero for any other element or vendor. Data is at value+6. */
unsigned vendor_id(unsigned type, const uint8_t *value, size_t size);
/* Payload must not overlap out. Zero means no bytes written. */
size_t vendor_element(uint8_t *out, size_t capacity, uint32_t pen, uint16_t id,
                      const uint8_t *data, size_t size);
