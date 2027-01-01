// SPDX-License-Identifier: BSD-3-Clause
// Stand-in for the ucode nl80211 module: two radios and one client.
const constants = {
	NLM_F_DUMP: 0x300, NL80211_IFTYPE_AP: 3,
	NL80211_CMD_GET_WIPHY: 1, NL80211_CMD_GET_INTERFACE: 5, NL80211_CMD_GET_STATION: 17
};
let failed = false;

function request(cmd, flags, attrs) {
	failed = getenv('FAKE_ERROR') == '1';
	if (failed)
		return null;
	switch (cmd) {
	case constants.NL80211_CMD_GET_INTERFACE:
		return [
			{ ifname: 'phy0-ap0', wiphy: 0, iftype: 3, wiphy_freq: 2437, channel_width: 1, wiphy_tx_power_level: 1500 },
			{ ifname: 'phy0-sta0', wiphy: 0, iftype: 2 },
			{ ifname: 'phy1-ap0', wiphy: 1, iftype: 3, wiphy_freq: 5220, channel_width: 3, wiphy_tx_power_level: 4294967171 },
			{ ifname: 'phy1-ap1', wiphy: 1, iftype: 3 }
		];
	case constants.NL80211_CMD_GET_WIPHY:
		return [
			{ wiphy: 0, wiphy_bands: [ { ht_capa: 2, freqs: [
				{ freq: 2437, max_tx_power: 2000 }, { freq: 2467, max_tx_power: 2000, no_ir: true },
				{ freq: 2484, max_tx_power: 2000, disabled: true } ] } ] },
			{ wiphy: 1, wiphy_bands: [ null, { ht_capa: 2, vht_capa: 1, freqs: [
				{ freq: 5180, max_tx_power: 1250 }, { freq: 5220, max_tx_power: 1100 },
				{ freq: 5260, max_tx_power: 2000, radar: true } ] } ] }
		];
	case constants.NL80211_CMD_GET_STATION:
		// The real module returns null without an error for an empty dump.
		return attrs.dev == 'phy0-ap0' ? [ { mac: '02:00:00:00:00:01',
			sta_info: { signal: -64, rx_bytes64: 4294967300, rx_bytes: 4, tx_bytes: 33 } } ] : null;
	}
}

function error() {
	return failed ? 'fake failure' : null;
}

export { constants as 'const', request, error };
