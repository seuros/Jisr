#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
# Runs the helper against tests/fake/nl80211.uc instead of a driver.
set -eu
cd "$(dirname "$0")/.."
command -v ucode >/dev/null || { echo "ucode missing: skipping"; exit 0; }
run() { ucode -L "$PWD/tests/fake" scripts/jisr-nl80211 "$@"; }
reject() { if "$@" 2>/dev/null; then echo "unexpected success: $*" >&2; exit 1; fi; }
test "$(run ap phy0-ap0)" = '0 6 20 15.00'
test "$(run ap phy1-ap0)" = '1 44 80 -1.25'
test "$(run ap phy1-ap1)" = '1 unknown unknown unknown'
reject run ap phy0-sta0
reject run ap
test "$(run channels 0)" = '6 20'
test "$(run channels 1 | tr '\n' ,)" = '36 12,44 11,'
reject run channels 7
test "$(run clients phy0-ap0)" = 'phy0-ap0 02:00:00:00:00:01 rssi_dbm=-64 rx_bytes=4294967300 tx_bytes=33 connected_s=unknown'
test -z "$(run clients phy1-ap0)"
run radios | grep -qx 'phy=1 dev=phy1-ap0 channel=44 width_mhz=80 driver_dbm=-1.25'
run radios | grep -qx 'phy=1 unrestricted_channel=36 limit_dbm=12.5'
run radios | grep -qx 'phy=0 ht40_advertised=1 vht_advertised=0'
run radios | grep -qx 'phy=1 ht40_advertised=1 vht_advertised=1'
FAKE_ERROR=1 reject run clients phy0-ap0
reject run
