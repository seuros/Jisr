#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
set -eu
cd "$(dirname "$0")/.."
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
export t PATH="$t:$PATH"
mkdir "$t/config" "$t/init.d" "$t/jisr"
sed "s|/tmp/|$t/|g;s|/etc/|$t/|g;s|/var/run/|$t/|g;s|/usr/share/jisr/|$t/|" scripts/jisr-identity > "$t/identity"
sed "s|/tmp/|$t/|g" scripts/pending.sh > "$t/pending.sh"
echo initial > "$t/config/jisr"
echo fixture > "$t/jisr/alternate.pem"
echo fixture > "$t/jisr/alternate.key"
cat > "$t/uci" <<'EOF'
#!/bin/sh
case "$1" in
	get) case "$2" in
		*.cert) echo "$t/jisr/ap.pem" ;;
		*.enabled) echo "${enabled:-1}" ;;
		*.auto_enroll|*.auto_renew) echo 1 ;;
		*) echo fixture ;;
	esac ;;
	changes) ;;
	*) echo "$*" >> "$t/log" ;;
esac
EOF
printf '#!/bin/sh\necho "${mode:--rw-------} 1 0 0"\n' > "$t/ls"
printf '#!/bin/sh\nexit 0\n' > "$t/sleep"
printf '#!/bin/sh\necho "$*" >> "$t/log"\n' > "$t/init.d/jisr"
cp "$t/init.d/jisr" "$t/jisr-provision"
printf '#!/bin/sh\ntest "$1" = --join\n' > "$t/jisrd"
printf '#!/bin/sh\ntest -f "$t/healthy"\n' > "$t/jisr-health"
chmod +x "$t"/jisr-* "$t"/jisrd "$t"/init.d/jisr "$t"/uci "$t"/sleep "$t"/ls
sh "$t/identity" enroll
grep -qx 'activate fixture fixture fixture' "$t/log"
if sh "$t/identity" renew; then exit 1; fi
grep -qx 'revert jisr' "$t/log"
test ! -d "$t/jisr-pending"
touch "$t/healthy"
if mode=-rw-r--r-- sh "$t/identity" renew; then exit 1; fi
# A pending change or a running helper blocks renewal; a dead helper does not.
mkdir "$t/jisr-pending"
echo ab > "$t/jisr-pending/id"
if sh "$t/identity" renew; then exit 1; fi
test -f "$t/jisr-pending/id"
rm "$t/jisr-pending/id"
if flock "$t/jisr.lock" sh "$t/identity" renew; then exit 1; fi
test -d "$t/jisr-pending"
sh "$t/identity" renew
grep -Fxq "set jisr.main.cert=$t/jisr/alternate.pem" "$t/log"
test "$(grep -cx 'commit jisr' "$t/log")" = 1
echo wrong > "$t/jisr/alternate.ready"
if sh "$t/identity" renew-ready; then exit 1; fi
sha256sum "$t/jisr/alternate.pem" | cut -d' ' -f1 > "$t/jisr/alternate.ready"
sh "$t/identity" renew-ready
test ! -e "$t/jisr/alternate.ready"
if sh "$t/identity" renew-ready; then exit 1; fi
# First activation follows the same rules as renewal.
sed "s|/tmp/|$t/|g;s|/etc/|$t/|g;s|/usr/share/jisr/|$t/|" scripts/jisr-provision > "$t/provision"
printf '#!/bin/sh\nexit 1\n' > "$t/pidof"
chmod +x "$t/pidof"
echo fixture > "$t/jisr/ap.pem"
echo fixture > "$t/fixture"
provision() { (cd "$t"; enabled=0 "$@" sh "$t/provision" check controller name serial); }
mkdir "$t/jisr-pending"
if provision flock "$t/jisr.lock"; then exit 1; fi
provision env
test ! -d "$t/jisr-pending"
mkdir "$t/jisr-pending"
echo ab > "$t/jisr-pending/id"
if provision env; then exit 1; fi
test -f "$t/jisr-pending/id"
