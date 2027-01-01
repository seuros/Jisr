// SPDX-License-Identifier: BSD-3-Clause
/* Names for the RFC 5415 and RFC 5416 numbers this agent uses. */
#pragma once

enum { CONTROL_PORT = 5246, DATA_PORT = 5247, PACKET_MAX = 2048 };

/* Control packet: 8-byte CAPWAP header, 8-byte control header, elements.
 * The message length counts from its own offset. */
enum { MSG_TYPE = 11, MSG_SEQ = 12, MSG_LENGTH = 13, MSG_FLAGS = 15, MSG_ELEMENTS = 16 };
enum { ELEMENT_HEADER = 4 };

/* RFC 5415 4.5.1.1. Every response is its request plus one. */
enum {
	DISCOVERY_REQUEST = 1,
	JOIN_REQUEST = 3,
	CONFIG_STATUS_REQUEST = 5,
	CONFIG_UPDATE_REQUEST = 7,
	WTP_EVENT_REQUEST = 9,
	CHANGE_STATE_REQUEST = 11,
	ECHO_REQUEST = 13
};

/* RFC 5415 4.6. Vendor Specific Payload is in vendor.h. */
enum {
	AC_DESCRIPTOR = 1,
	AC_NAME = 4,
	CONTROL_IPV4 = 10,
	CAPWAP_TIMERS = 12,
	DISCOVERY_TYPE = 20,
	LOCATION_DATA = 28,
	LOCAL_IPV4 = 30,
	RADIO_ADMIN_STATE = 31,
	RADIO_OPER_STATE = 32,
	RESULT_CODE = 33,
	SESSION_ID = 35,
	STATISTICS_TIMER = 36,
	WTP_BOARD_DATA = 38,
	WTP_DESCRIPTOR = 39,
	WTP_TUNNEL_MODE = 41,
	WTP_MAC_TYPE = 44,
	WTP_NAME = 45,
	WTP_REBOOT_STATS = 48,
	ECN_SUPPORT = 53
};
/* RFC 5416 6. */
enum { TX_POWER = 1041, WTP_RADIO_INFO = 1048 };

/* RFC 5415 4.6.35: failed, with service kept or lost. */
enum { REJECTED = 12, NO_SERVICE = 13 };

enum { SERIAL_MAX = 32, SESSION_ID_SIZE = 16 };
