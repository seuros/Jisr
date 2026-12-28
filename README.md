# Jisr (جسر)

Jisr is a CAPWAP agent for OpenWrt access points. `jisrd` reads channel
utilization, client counts, signal strength and driver counters through
nl80211. You can query it locally without a controller.

For remote monitoring, `jisrd` maintains a mutually authenticated DTLS
session with a CAPWAP controller. Client traffic stays on the AP's local
bridge. If the controller goes offline, `jisrd` reconnects without
restarting Wi-Fi.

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
The package does not include a backend for changing wireless settings.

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
/etc/init.d/jisr status
```

Optional discovery (`jisrd --discover 192.0.2.10 ap-01`) is unencrypted.
Use a public identifier only. Discovery neither authenticates the controller
nor enrolls the AP.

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
