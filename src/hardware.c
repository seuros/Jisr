// SPDX-License-Identifier: BSD-3-Clause
#include "hardware.h"
#include "metrics.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

struct hardware hw;

int detect_hardware(void)
{
	char line[256];
	FILE *board = fopen("/tmp/sysinfo/board_name", "r");
	if (!board) {
		if (!access("/etc/openwrt_release", F_OK)) return -1;
		/* Deterministic non-OpenWrt profile for the controller tests. */
		hw = (struct hardware){"Jisr lab", "virtual", "jisr", {RADIO_2GHZ, RADIO_5GHZ}};
		return 0;
	}
	int ok = fgets(line, sizeof line, board) != NULL;
	fclose(board);
	if (!ok) return -1;
	line[strcspn(line, "\r\n")] = 0;
	if (!strcmp(line, "tplink,archer-c60-v2"))
		hw = (struct hardware){.model = "Archer C60 v2", .revision = "v2"};
	else if (!strcmp(line, "tplink,tl-wr902ac-v3"))
		hw = (struct hardware){.model = "TL-WR902AC v3", .revision = "v3"};
	else {
		/* Only explicit operator opt-in for unqualified dual-radio boards.
		 * Do not let a generic model grant firmware or board permissions. */
		static char model[64];
		if (access("/etc/jisr/allow-generic", F_OK) || !*line ||
		    strlen(line) >= sizeof model ||
		    strspn(line, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789,._-") != strlen(line))
			return -1;
		strcpy(model, line);
		hw = (struct hardware){.model = model, .revision = "generic"};
	}
	if (gethostname(hw.hostname, sizeof hw.hostname - 1)) return -1;

	struct radio radios[2];
	collect(radios);
	if (!strcmp(hw.revision, "generic") &&
	    !((radios[0].bands == RADIO_2GHZ && radios[1].bands == RADIO_5GHZ) ||
	      (radios[0].bands == RADIO_5GHZ && radios[1].bands == RADIO_2GHZ))) return -1;
	for (int i = 0; i < 2; i++) {
		if (!radios[i].bands) return -1;
		hw.radio[i] = radios[i].bands;
	}
	return 0;
}
