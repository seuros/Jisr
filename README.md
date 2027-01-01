# Jisr (جسر)

Jisr is a CAPWAP agent for OpenWrt access points. `jisrd` reads channel
utilization, client counts, signal strength and driver counters through
nl80211. You can query it locally without a controller.

For remote monitoring, `jisrd` maintains a mutually authenticated DTLS
session with a CAPWAP controller. Client traffic stays on the AP's local
bridge. If the controller goes offline, `jisrd` reconnects without
restarting Wi-Fi.

The package also changes Wi-Fi settings safely, renews certificates and
recovers stopped radios. You can run these tools yourself over SSH or let
an authenticated controller request the supported changes.

Tested on the TP-Link TL-WR902AC v3 and Archer C60 v2.

## Install on OpenWrt

Use an OpenWrt build tree or SDK configured for your target. From the
Jisr repository root, link the package into that tree:

```sh
OPENWRT=/absolute/path/to/openwrt
ln -s "$PWD/packaging/openwrt" "$OPENWRT/package/jisr"
make -C "$OPENWRT" menuconfig
make -C "$OPENWRT" package/jisr/compile V=s
```

Select `jisr` as a module under `Network` and install the resulting package
on the AP. The [default configuration](packaging/openwrt/jisr.config)
leaves the service and per-client reporting disabled.

## Local usage

```sh
jisrd --capabilities  # Board and radio capabilities
jisrd --metrics       # Radio health, client counts and signal strength
jisrd --survey        # Channel survey data
```

## Controller configuration

Jisr implements a subset of RFC 5415 and RFC 5416. Detailed radio reports
require negotiated extensions. Manara is the only controller tested so far.

**A controller that passes authentication can change Wi-Fi settings.** It can
rename the primary SSIDs and set the channel, width and transmit power of an
idle radio. The AP checks each request and reverts it after 120 seconds unless
the controller confirms it. Connect only to a controller you trust.

Standard CAPWAP transmit power changes are off by default because the AP
commits them without a separate confirmation. Set `jisr.main.standard_power`
to `1` to allow them.

Configure the controller to trust the AP's certificate. On the AP, set the
clock and install the CA certificate, device certificate and private key.
Only the service account should be able to read the key. Allow UDP ports
5246 and 5247 between the AP and controller.

Test a single Join before starting the service. Replace `192.0.2.10` with
the controller address, `ac.example.org` with the DNS name on its
certificate and `ap-01` with the AP identifier.

```sh
jisrd --join 192.0.2.10 ac.example.org ap-01 \
  /etc/jisr/ca.pem /etc/jisr/ap.pem /etc/jisr/ap.key
```

After a successful Join, use `--run` with the same arguments for a
foreground session. Stop it before enabling the persistent service:

```sh
uci set jisr.main.controller='192.0.2.10'
uci set jisr.main.dns_name='ac.example.org'
uci set jisr.main.serial='ap-01'
uci set jisr.main.enabled='1'
uci commit jisr
/etc/init.d/jisr enable
/etc/init.d/jisr restart
jisr-health
```

Optional discovery (`jisrd --discover 192.0.2.10 ap-01`) is unencrypted.
Use a public identifier only. Discovery neither authenticates the controller
nor enrolls the AP.

## Change Wi-Fi settings

Run these commands on the AP. `check` validates a change without applying it.
`apply` reloads Wi-Fi and starts a 120-second timer. Test connectivity, then
run `confirm` to save the change or `cancel` to undo it. If you do neither,
the AP reverts. The exception is when something else edits the wireless
configuration meanwhile: Jisr then leaves it for you to review. The first argument is an ID you choose, in lowercase hex.

```sh
jisr-manage check a1 radio0.channel=6
jisr-manage apply a1 radio0.channel=6
jisr-manage confirm a1
```

| Setting | Values |
| --- | --- |
| `radioN.channel` | 1, 6 or 11 on 2.4 GHz; 36 or 44 on 5 GHz |
| `radioN.htmode` | `HT20` on 2.4 GHz; `VHT20`, `VHT40` or `VHT80` on 5 GHz |
| `radioN.txpower` | 1 to 20 dBm |
| `radioN.country` | The code in `jisr.main.country` |
| `radioN.disabled` | 0 or 1, if `jisr.main.manage_radioN` is `1` |
| `default_radioN.ssid` | Up to 32 letters, digits, spaces, `.`, `_` and `-` |
| `default_radioN.hidden`, `.isolate` | 0 or 1 |
| `default_radioN.security` | `psk2`, `sae-mixed` or `sae`; reads the passphrase from standard input |
| `default_radioN.roam` | Four hex digits for the 802.11r mobility domain; needs full `wpad` |
| `jisr_guestN.profile` | `VLAN.SECURITY.SSID` or `off`; reads the passphrase from standard input |

`N` is 0 or 1. Radio numbering differs between boards, so check the band
first. Follow your local channel and power limits. Jisr refuses an SSID that
belongs to a network it does not manage, such as a rescue network.

Keep wired access available. A reload can interrupt every SSID on the radio.
Security and roaming changes need OpenWrt 25.12 or later, which uses `apk`.

## Other tools on the AP

| Command | Purpose |
| --- | --- |
| `jisr-health` | Check the controller session and both radios |
| `jisr-report radios`, `clients`, `events` or `diagnose` | Report live state; client reports include MAC addresses |
| `jisr-recovery revision` | Print the revision of the current wireless configuration |
| `jisr-recovery snapshot REVISION` | Save that configuration |
| `jisr-recovery restore SAVED CURRENT` | Apply its supported settings again and print an ID to confirm |
| `jisr-provision` | Test the controller connection, then enable the service |
| `jisr-identity renew` | Switch to the certificate in the unused slot (`ap` or `alternate`), or keep the old one if it fails |
| `jisr-mobility` | Exchange neighbor reports and suggest a roam with 802.11v |
| `jisr-upgrade` | Verify a signed OpenWrt image, then flash it |
| `jisr-led locate` | Blink the LEDs on the two tested boards |

`jisr-upgrade` needs your own `usign` public key in `/etc/jisr/firmware.pub`.
**The 120-second rollback does not cover firmware upgrades.**

These options in `/etc/config/jisr` are off unless you set them to `1`:

| Option | Effect |
| --- | --- |
| `auto_enroll` | Enroll at boot using the configured controller and installed certificate |
| `auto_renew` | Allow `jisr-identity renew-ready` to use a staged certificate |
| `recover_radio0`, `recover_radio1` | Bring the radio back up if it stops while Ethernet is connected |
| `manage_radio0`, `manage_radio1` | Allow `jisr-manage` to turn the radio on or off |
| `mobility` | Allow neighbor reports and roaming suggestions |
| `own_neighbors` | Allow Jisr to replace the whole neighbor list |
| `guestVLAN`, such as `guest42` | Allow guest SSIDs on that VLAN, which you must create first |

## Build and test on Linux

The build requires a C11 compiler, CMake 3.16 or newer and mbed TLS 3.6
with DTLS, X.509, PEM file support and timing enabled.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

Use `-DJISR_DTLS=OFF` to build without authenticated sessions. Outside
OpenWrt, `jisrd` uses a simulated board profile.

## License

[BSD 3-Clause](COPYING) © 2026 Abdelkader Boudih
