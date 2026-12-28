// SPDX-License-Identifier: BSD-3-Clause
#include "../src/netlink.c"
#undef NDEBUG
#include <assert.h>

int main(void)
{
	struct radio phy[2] = {0};
	struct {
		struct nlattr id;
		unsigned index;
		struct nlattr bands, band, field;
		unsigned value;
	} msg = {{8, NL80211_ATTR_WIPHY}, 0, {16, NL80211_ATTR_WIPHY_BANDS},
		 {12, NL80211_BAND_2GHZ}, {8, NL80211_BAND_ATTR_FREQS}, 0};
	struct attrs a = {(void *)&msg, sizeof msg};
	parse(NL80211_CMD_GET_WIPHY, a, phy);
	assert(!phy[0].has_caps);
	msg.field = (struct nlattr){6, NL80211_BAND_ATTR_HT_CAPA};
	memcpy(&msg.value, &(unsigned short){2}, 2);
	parse(NL80211_CMD_GET_WIPHY, a, phy);
	assert(phy[0].has_caps && phy[0].caps == 1);
	msg.index = 1;
	msg.band.nla_type = NL80211_BAND_5GHZ;
	parse(NL80211_CMD_GET_WIPHY, a, phy);
	msg.field = (struct nlattr){8, NL80211_BAND_ATTR_VHT_CAPA};
	parse(NL80211_CMD_GET_WIPHY, a, phy);
	assert(phy[1].has_caps && phy[1].caps == 3 && phy[0].caps == 1);
}
