#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
set -eu
cd "$(dirname "$0")/.."
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
export t PATH="$t:$PATH"
sed "s|/tmp/|$t/|g" scripts/pending.sh > "$t/pending.sh"
sed "s|/tmp/|$t/|g;s|/etc/|$t/|g;s|/usr/share/jisr/|$t/|;s|/sys/class/net/eth0/|$t/|g;s|/proc/uptime|$t/uptime|g;s/sleep 2/:/" \
	scripts/jisr-recovery > "$t/recover"
cat > "$t/uci" <<'EOF'
#!/bin/sh
case "$*" in
	'changes wireless') ;;
	'-q -c '*' get wireless.radio0.channel') echo 6 ;;
	'-q get wireless.radio0.channel') echo 1 ;;
	'get jisr.main.recover_radio0') echo 1 ;;
	'get wireless.radio0.disabled') echo 0 ;;
	*) exit 1 ;;
esac
EOF
cat > "$t/wifi" <<'EOF'
#!/bin/sh
case "$1" in
	status) echo sample >> "$t/samples"; wc -l < "$t/samples" ;;
	up) echo "$2" >> "$t/actions" ;;
	*) exit 1 ;;
esac
EOF
cat > "$t/jsonfilter" <<'EOF'
#!/bin/sh
case "$4" in
	*.up) if [ "$(cat "$2")" = 3 ]; then echo "${third:-false}"; else echo false; fi ;;
	*.pending) echo "${pending:-false}" ;;
	*.disabled) echo "${disabled:-false}" ;;
esac
EOF
cat > "$t/jisr-manage" <<'EOS'
#!/bin/sh
echo "$*" > "$t/managed"
EOS
chmod +x "$t"/jisr-manage "$t"/recover "$t"/wifi "$t"/jsonfilter "$t"/uci
reject() { if recover recover radio0; then exit 1; fi; }
echo '100.01 0' > "$t/uptime"
echo 1 > "$t/carrier"
third=true reject
pending=true reject
disabled=true reject
echo 0 > "$t/carrier"
reject
test ! -e "$t/actions"
echo 1 > "$t/carrier"
recover recover radio0
reject
test "$(cat "$t/actions")" = radio0
echo '1900.01 0' > "$t/uptime"
recover recover radio0
test "$(wc -l < "$t/actions")" -eq 2
# Restore stages only what differs and returns the ID to confirm.
mkdir "$t/config"
echo saved > "$t/config/wireless"
rev=$(recover revision)
recover snapshot "$rev"
pending=$(recover restore "$rev" "$rev")
id=${pending#pending=}
test "${#id}" = 32
test "$(cat "$t/managed")" = "apply $id $rev radio0.channel=6"
