/* SPDX-License-Identifier: BSD-3-Clause */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Offline only. Payload must not overlap out. Zero means no bytes written. */
size_t vendor_element(uint8_t *out, size_t capacity, uint32_t pen, uint16_t id,
                      const uint8_t *data, size_t size);
