// SPDX-License-Identifier: BSD-3-Clause
#include <stdio.h>
#include <string.h>
#include "discovery.h"
#include "hardware.h"
#include "metrics.h"

int main(int argc, char **argv)
{
	if (argc == 2 && !strcmp(argv[1], "--version")) {
		puts("jisrd " JISR_VERSION);
		return 0;
	}

	if (argc == 2 && !strcmp(argv[1], "--survey")) {
		print_survey();
		return 0;
	}
	if (argc == 2 && !strcmp(argv[1], "--metrics")) {
		print_metrics();
		return 0;
	}
	if (detect_hardware()) {
		fputs("Unsupported OpenWrt board or missing radios; check iw phy\n", stderr);
		return 1;
	}
	if (argc == 2 && !strcmp(argv[1], "--capabilities")) {
		printf("%s (%s): local MAC, local bridge, CCMP", hw.model, hw.hostname);
		for (int i = 0; i < 2; i++)
			printf("; phy%d=%s", i, hw.radio[i] == 13 ? "b/g/n" :
			       hw.radio[i] == 10 ? "a/n" : "a/b/g/n");
		puts("");
		return 0;
	}
	if (argc == 4 && !strcmp(argv[1], "--discover"))
		return discover(argv[2], argv[3]);
#ifdef JISR_DTLS
	if (argc == 8 && (!strcmp(argv[1], "--join") || !strcmp(argv[1], "--run")))
		return join_ac(argv[2], argv[3], argv[4], argv[5], argv[6], argv[7],
			       !strcmp(argv[1], "--run"));
	fputs("Usage: jisrd --join|--run AC_IPV4 DNS_NAME SERIAL CA_PEM CERT_PEM KEY_PEM\n", stderr);
#endif
	fputs("Usage: jisrd --version | --capabilities | --metrics | --survey | --discover AC_IPV4 SERIAL\n", stderr);
	return 2;
}
