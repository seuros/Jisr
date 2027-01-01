#!/bin/sh
# SPDX-License-Identifier: BSD-3-Clause
set -eu
cd "$(dirname "$0")/.."
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
export t PATH="$t:$PATH"
for tool in jisr-manage jisr-upgrade jisr-recovery pending.sh; do
	sed -e "s|/tmp/|$t/|g;s|/etc/|$t/|g;s|/sys/class/net/|$t/|g;s|/usr/share/jisr/|$t/|;s/rollback_s=120/rollback_s=2/;s/tries=5/tries=2/;s/^\t\t\tsleep 1$/\t\t\tsleep 0.2/;s/^sleep 1$/sleep 0.3/;s/sleep 3;/sleep 1;/" \
		"scripts/$tool" > "$t/$tool"
done
mkdir "$t/config" "$t/sysinfo" "$t/jisr"
touch "$t/config/wireless"
cat > "$t/uci" <<'EOF'
#!/bin/sh
case "$1" in
	changes) test ! -e "$t/no-uci" ;;
	show) for net in rescue jisr_guest1 default_radio0; do echo "wireless.$net.ssid='x'"; done ;;
	-q) shift; exec uci "$@" ;;
	get) case "$2" in wireless.rescue.ssid) echo Rescue;; wireless.jisr_guest1.ssid) echo Cafe;;
		wireless.default_radio0.ssid) echo Home;; *.jisr_owned) echo "${owned:-1}";; *.mode) echo ap;; *.band) echo 2g;; *.encryption) echo psk2;;
		jisr.main.country) echo MA;; jisr.main.guest42) echo 1;;
		network.guest42) echo interface;; network.guest42.device) echo br-lan.42;;
		*.channel) echo 1;; *.htmode) echo HT20;;
		*.device) echo "$2" | cut -d. -f2 | cut -d_ -f2;; *) echo wifi-iface;; esac ;;
	-c) if test "$5" = batch; then cat >> "$4/wireless"; else echo "$6" >> "$4/wireless"; fi ;;
	commit|revert) echo "$1" >> "$t/events"; rm "$t/.uci/wireless" ;;
	*) exit 2 ;;
esac
EOF
printf '#!/bin/sh\necho wpad-mbedtls\n' > "$t/apk"
printf '#!/bin/sh\n[ "$1" = status ] || echo reload >> "$t/events"\n' > "$t/wifi"
printf '#!/bin/sh\necho "upgrade $1" >> "$t/events"\n' > "$t/sysupgrade"
# procd runs the rollback watchdog, outside the caller's process group.
cat > "$t/ubus" <<'EOS'
#!/bin/sh
case "$*" in
	'call hostapd.ap get_clients')
		test ! -e "$t/no-hostapd" || exit 4
		if test -e "$t/garbled"; then echo '{"clients":false}'; exit; fi
		if test -e "$t/busy"; then echo '{"clients":{"x":{"authorized":true}}}'; else echo '{"clients":{}}'; fi
		exit ;;
esac
test "$1" = call && test "$2" = service || exit 2
echo "ubus $3" >> "$t/events"
case "$3" in
	set)
		test ! -e "$t/no-procd" || exit 1
		name=$(echo "$4" | sed 's/^{"name":"\([^"]*\)".*/\1/')
		set -- $(echo "$4" | sed -n 's/.*"name":"jisr-rollback-[a-f0-9]*".*"command":\["\([^"]*\)","\(watch\)","\([a-f0-9]*\)"\].*/\1 \2 \3/p')
		test "$#" = 3 || exit 2
		setsid "$@" </dev/null >/dev/null 2>&1 8>&- 9>&- &
		echo "$!" > "$t/service.$name" ;;
	delete)
		name=$(echo "$4" | sed 's/^{"name":"\([^"]*\)"}$/\1/')
		pid=$(cat "$t/service.$name")
		rm "$t/service.$name"
		kill "$pid" 2>/dev/null || : ;;
	*) exit 2 ;;
esac
EOS
chmod +x "$t"/ubus "$t"/jisr-* "$t"/uci "$t"/wifi "$t"/apk "$t"/sysupgrade
reject() { if "$@"; then echo "unexpected success: $*" >&2; exit 1; fi; }
rev=$(jisr-recovery revision)
test "$(jisr-recovery snapshot "$rev")" = "$rev"
reject jisr-recovery restore "$rev" stale
reject jisr-recovery restore stale "$rev"
reject jisr-recovery recover radio0
jisr-manage check ab radio0.country=MA
reject jisr-manage check ab radio0.country=US
reject jisr-manage check ab radio0.disabled=1
reject jisr-manage check ab jisr_guest0.profile=43.sae.Visitors </dev/null
reject jisr-manage check ab default_radio0.security=none </dev/null
echo short | reject jisr-manage check ab default_radio0.security=sae
echo synthetic-example | reject jisr-manage check ab jisr_guest0.profile=42.sae.Visitors default_radio0.security=sae
echo synthetic-example | jisr-manage apply ab jisr_guest0.profile=42.sae.Visitors
grep -Fxq wireless.jisr_guest0.network=guest42 "$t/.uci/wireless"
grep -Fxq wireless.jisr_guest0.ieee80211w=2 "$t/.uci/wireless"
grep -Fxq wireless.jisr_guest0.isolate=1 "$t/.uci/wireless"
jisr-manage cancel ab
echo synthetic-example | jisr-manage check ac default_radio0.security=sae-mixed default_radio1.security=sae-mixed
mkdir -p "$t/ap/phy80211"
echo 0 > "$t/ap/phy80211/index"
cat > "$t/jsonfilter" <<'EOF'
#!/bin/sh
case "$4" in
	*radio1.*ifname) echo ap ;;
	*radio0.*ifname) test ! -e "$t/ambiguous" || echo ap ;;
	*.up) echo true ;;
	*.pending) if test -e "$t/reloading"; then echo true; else echo false; fi ;;
	*.section) echo default_radio1 ;;
	'@.clients') sed 's/^{"clients":\(.*\)}$/\1/;s/^{}$/{ }/' "$2" ;;
esac
EOF
cat > "$t/jisr-nl80211" <<'EOF'
#!/bin/sh
case "$*" in
	'ap ap') echo "${PHY:-0} $(cat "$t/tuned") $(cat "$t/reading" 2>/dev/null || echo unknown)" ;;
	'channels 0') cat "$t/limits" ;;
	*) exit 1 ;;
esac
EOF
printf '6 15\n1 20\n' > "$t/limits"
chmod +x "$t/jisr-nl80211" "$t/jsonfilter"
tuned() { echo "$1 $2" > "$t/tuned"; } # channel, width
tuned 1 20
rev=$(jisr-manage check c1 revision jrc2:0:2:6:0:15)
reject jisr-manage check c1 revision jrc2:0:2:6:0:16
touch "$t/ambiguous"
reject jisr-manage check c1 revision jrc2:0:2:6:0:15
rm "$t/ambiguous"
touch "$t/busy"
reject jisr-manage apply c1 "$rev" jrc2:0:2:6:0:15
rm "$t/busy"
# No answer from hostapd is not the same as no clients.
touch "$t/no-hostapd"
reject jisr-manage apply c1 "$rev" jrc2:0:2:6:0:15
rm "$t/no-hostapd"
touch "$t/garbled"
reject jisr-manage apply c1 "$rev" jrc2:0:2:6:0:15
rm "$t/garbled"
# Staged changes that cannot be read are not the same as none.
touch "$t/no-uci"
reject jisr-manage check c1 revision jrc2:0:2:6:0:15
reject jisr-recovery snapshot "$(jisr-recovery revision)"
rm "$t/no-uci"
# An apply that publishes after the watchdog expired is still reverted.
mkdir "$t/jisr-pending"
sh -c 'exec 8> "$t/jisr.lock"; flock 8; sleep 3; echo c0 > "$t/jisr-pending/id"' &
reloads=$(grep -c reload "$t/events" || :)
jisr-manage watch c0
test ! -e "$t/jisr-pending"
test "$(grep -c reload "$t/events")" = "$((reloads + 1))"
jisr-manage apply c1 "$rev" jrc2:0:2:6:0:15
grep -Fxq wireless.radio1.channel=6 "$t/.uci/wireless"
grep -Fxq wireless.radio1.txpower=15 "$t/.uci/wireless"
jisr-manage cancel c1
grep -qx 'ubus delete' "$t/events"
touch "$t/no-procd"
reject jisr-manage apply c1 "$rev" jrc2:0:2:6:0:15
test ! -e "$t/.uci/wireless"
test ! -e "$t/jisr-pending"
rm "$t/no-procd"
for bad in 0:2:6:20:0 0:2:0:0:0 0:2:6:15; do
	reject jisr-manage check c1 revision "jrc2:$bad"
done
jisr-manage apply c2 "$rev" jrc2:0:2:0:0:10
reject jisr-manage confirm c2
echo 10.00 > "$t/reading"
reject env PHY=1 jisr-manage confirm c2
echo 13.00 > "$t/reading"
reject jisr-manage confirm c2
sleep 2
test ! -e "$t/.uci/wireless"
test ! -e "$t/jisr-pending"
! grep -qx commit "$t/events" || exit 1
jisr-manage apply c3 "$rev" jrc2:0:2:6:0:15
echo 15.00 > "$t/reading"
reject jisr-manage confirm c3
tuned 6 40
reject jisr-manage confirm c3
tuned 6 20
touch "$t/reloading"
reject jisr-manage confirm c3
rm "$t/reloading"
jisr-manage confirm c3
tuned 1 20
jisr-manage apply c4 "$rev" jrc2:0:2:6:0:0
reject jisr-manage confirm c4
tuned 6 20
rm "$t/reading"
jisr-manage confirm c4
test "$(grep -cx commit "$t/events")" = 2
cp "$t/uci" "$t/uci.2g"
# The same path on 5 GHz: widen without moving, then verify the live width.
sed -i 's/echo 2g;;/echo 5g;;/;s/channel) echo 1;;/channel) echo 36;;/;s/echo HT20/echo VHT40/' "$t/uci"
limits() { for n in "$@"; do echo "$n 23"; done > "$t/limits"; }
tuned 36 40
limits 36 40 44 48
for bad in 36:160:0 36:30:0 0:0:0 36:80x:0; do reject jisr-manage check d1 revision "jrc2:0:5:$bad"; done
limits 36 40 44
reject jisr-manage check d1 revision jrc2:0:5:0:80:0
limits 36 40 44 48
rev=$(jisr-manage check d1 revision jrc2:0:5:0:80:0)
jisr-manage check d1 revision jrc2:0:5:44:40:20
jisr-manage check d1 revision jrc2:0:5:44:80:0
jisr-manage apply d1 "$rev" jrc2:0:5:0:80:0
grep -Fxq wireless.radio1.htmode=VHT80 "$t/.uci/wireless"
! grep -q channel "$t/.uci/wireless" || exit 1
reject jisr-manage confirm d1
tuned 36 80
jisr-manage confirm d1
mv "$t/uci.2g" "$t/uci"
reject jisr-manage check abc radio0.channel=36
reject jisr-manage check abc rescue.hidden=1
reject jisr-manage check abc radio0.txpower=30
reject jisr-manage check abc rescue.ssid=New
reject jisr-manage check abc default_radio1.ssid=Rescue
jisr-manage check abc default_radio1.ssid=Home
jisr-manage check abc default_radio1.ssid=Cafe
reject env owned=0 jisr-manage check abc default_radio1.ssid=Cafe
jisr-manage check abc default_radio1.ssid=Rescue2
echo synthetic-example | reject jisr-manage check abc jisr_guest0.profile=42.sae.Rescue
reject jisr-manage check abc 'default_radio0.ssid=bad;name'
rev=$(jisr-manage check abc revision 'default_radio0.ssid=New AP' 'default_radio1.ssid=New AP')
reject jisr-manage apply abc deadbeef default_radio0.ssid=New
jisr-manage apply aa "$rev" 'default_radio0.ssid=New AP' 'default_radio1.ssid=New AP'
test "$(grep -c 'ssid=New AP' "$t/.uci/wireless")" = 2
jisr-manage cancel aa
test ! -e "$t/.uci/wireless"
jisr-manage check abc radio0.channel=6 default_radio0.roam=babe
test ! -e "$t/.uci/wireless"
jisr-manage apply abc default_radio0.hidden=1
reject jisr-manage confirm def
jisr-manage confirm abc
grep -qx commit "$t/events"
jisr-manage apply def radio0.channel=1
sleep 2
grep -qx revert "$t/events"
test ! -e "$t/jisr-pending"
# A confirm or cancel killed while holding the lock must not stop the watchdog.
jisr-manage apply e1 default_radio0.hidden=1
sh -c 'exec 9< "$t/jisr-pending/id"; flock 9; kill -9 $$' || :
sleep 3
test ! -e "$t/.uci/wireless"
test ! -e "$t/jisr-pending"
# The same after the commit itself: reload, clean up, and accept new work.
jisr-manage apply e2 default_radio0.hidden=1
rm "$t/.uci/wireless"
reject jisr-manage cancel e2
sleep 3
test ! -e "$t/jisr-pending"
# A survivor of the killed holder may still be writing. Wait for it, then revert.
jisr-manage apply e4 default_radio0.hidden=1
sh -c 'exec 9< "$t/jisr-pending/id"; flock 9; sleep 3 & kill -9 $$' || :
sleep 2.5
test -e "$t/.uci/wireless"
sleep 1.5
test ! -e "$t/jisr-pending"
# A killed check leaves no ID: the next one cleans up. A pending change stays.
mkdir "$t/jisr-pending"
jisr-manage check e5 default_radio0.hidden=1
jisr-manage apply e5 default_radio0.hidden=1
reject jisr-manage check e6 default_radio0.hidden=1
reject jisr-recovery snapshot "$(jisr-recovery revision)"
jisr-manage cancel e5
# While someone is working, even an empty directory is theirs.
(exec 8> "$t/jisr.lock"; flock 8; reject jisr-manage check e6 default_radio0.hidden=1)
# Every watchdog removes its own service, including one that never published.
jisr-manage apply e7 default_radio0.hidden=1
rm -r "$t/jisr-pending" "$t/.uci/wireless"
sleep 2
! ls "$t"/service.* 2>/dev/null || exit 1
# A damaged verification record proves nothing.
for record in 'radio radio1 ap 0 6 20' 'radio radio1 ap 0 6 20 15 x' 'power ap 0 15' ''; do
	jisr-manage apply e3 default_radio0.hidden=1
	printf '%s' "$record${record:+
}" > "$t/jisr-pending/applied"
	reject jisr-manage confirm e3
	jisr-manage cancel e3
done
command -v usign >/dev/null || { echo "usign missing: skipping firmware fixtures"; exit 0; }
echo testboard > "$t/sysinfo/board_name"
echo DISTRIB_REVISION=r1 > "$t/openwrt_release"
usign -G -s "$t/secret" -p "$t/jisr/firmware.pub"
printf demo > "$t/image"
hash=$(sha256sum "$t/image")
echo "testboard r1 r2 4 ${hash%% *}" > "$t/manifest"
usign -S -m "$t/manifest" -s "$t/secret" -x "$t/sig"
send() {
	cat "$t/manifest" "$t/sig" "$t/image" |
		jisr-upgrade "$1" "$(wc -c < "$t/manifest")" "$(wc -c < "$t/sig")" "$2"
}
reject send verify r3
echo wrong > "$t/sysinfo/board_name"
reject send verify r2
echo testboard > "$t/sysinfo/board_name"
printf fake > "$t/image"
reject send verify r2
printf demo > "$t/image"
send verify r2
test "$(grep -c '^upgrade' "$t/events")" = 1
grep -qx 'upgrade -T' "$t/events"
send flash r2
sleep 2
grep -qx "upgrade $t/jisr-pending/image.bin" "$t/events"
