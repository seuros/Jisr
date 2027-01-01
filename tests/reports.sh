#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
set -eu
cd "$(dirname "$0")/.."
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
export t PATH="$t:$PATH"
cat > "$t/jisr-nl80211" <<'EOF'
#!/bin/sh
test "$1" = clients || exit 1
test ! -e "$t/broken" || exit 1
test -e "$t/second" || echo 'phy0-ap0 02:00:00:00:00:01 rssi_dbm=-64'
EOF
cat > "$t/sleep" <<'EOF'
#!/bin/sh
test ! -f "$t/second" || exit 1
touch "$t/second"
EOF
chmod +x "$t/jisr-nl80211" "$t/sleep"
scripts/jisr-report events > "$t/out"
grep -q 'disassociated phy0-ap0 02:00:00:00:00:01' "$t/out"
# A failed query is not a departure.
rm "$t/second"
printf '#!/bin/sh\ntouch "$t/broken"\n' > "$t/sleep"
if scripts/jisr-report events > "$t/out"; then exit 1; fi
test ! -s "$t/out"
