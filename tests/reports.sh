#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
export t PATH="$t:$PATH"
cat > "$t/iw" <<'EOF'
#!/bin/sh
case "$*" in
	dev) printf 'phy#0\n Interface phy0-ap0\n type AP\n' ;;
	'dev phy0-ap0 info') printf 'wiphy 0\nchannel 6 (2437 MHz), width: 20 MHz\ntxpower 15.00 dBm\n' ;;
	'dev phy0-ap0 station dump')
		if test -e "$t/second"; then exit 0; fi
		printf 'Station 02:00:00:00:00:01\nrx bytes: 4294967300\ntx bytes: 33\nsignal: -64 dBm\n' ;;
	'phy phy0 info'|'phy phy1 info') printf 'VHT Capabilities\n* 2437.0 MHz [6] (20.0 dBm)\n' ;;
	*) exit 1 ;;
esac
EOF
cat > "$t/sleep" <<'EOF'
#!/bin/sh
test ! -f "$t/second" || exit 1
touch "$t/second"
EOF
chmod +x "$t/iw" "$t/sleep"
scripts/jisr-report radios > "$t/out"
grep -q 'channel=6 width_mhz=20 driver_dbm=15.00' "$t/out"
grep -q 'unrestricted_channel=6 limit_dbm=20.0' "$t/out"
scripts/jisr-report clients | grep -q 'rssi_dbm=-64 rx_bytes=4294967300 tx_bytes=33'
scripts/jisr-report events | grep -q 'disassociated phy0-ap0 02:00:00:00:00:01'
