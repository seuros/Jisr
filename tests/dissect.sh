#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
# Synthetic, post-DTLS control bytes only. No capture interface or traffic.
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if [ "$#" -gt 0 ]; then
    cmp txpower.hex "$1"
fi
awk '
    length($0) != 48 || /[^[:xdigit:]]/ { exit 1 }
    {
        printf "0000"
        for (i=1; i<=48; i+=2) printf " %s", substr($0,i,2)
        print "\n"
    }
' txpower.hex > "$tmp/dump"
text2pcap -q -u 5246,5246 "$tmp/dump" "$tmp/control.pcapng"
tshark -nr "$tmp/control.pcapng" -T fields -E separator=, \
    -e capwap.control.header.message_type \
    -e capwap.control.header.sequence_number \
    -e capwap.control.header.message_element_length \
    -e capwap.control.message_element.ieee80211_tx_power.radio_id \
    -e capwap.control.message_element.ieee80211_tx_power.current_tx_power \
    -e capwap.control.message_element.result_code \
    -e _ws.expert.message > "$tmp/observed"
diff -u - "$tmp/observed" <<'EXPECTED'
7,42,11,2,100,,
8,42,11,,,0,
7,43,11,2,10,,
8,43,11,,,12,
7,255,11,2,100,,
8,255,11,,,13,
EXPECTED
