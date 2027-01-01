// SPDX-License-Identifier: BSD-3-Clause
#include "metrics.h"
#include <linux/genetlink.h>
#include <linux/nl80211.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

/* IEEE 802.11 9.4.2.55.2, supported channel width set. */
enum { HT_CAP_WIDTH_40 = 2 };
enum { SURVEY_MIN_MS = 50 };

struct attrs { const unsigned char *data; unsigned len; };

static struct attrs get(struct attrs a, unsigned type)
{
	while (a.len >= NLA_HDRLEN) {
		struct nlattr h;
		memcpy(&h, a.data, sizeof h);
		if (h.nla_len < NLA_HDRLEN || h.nla_len > a.len) break;
		if ((h.nla_type & NLA_TYPE_MASK) == type)
			return (struct attrs){a.data + NLA_HDRLEN, h.nla_len - NLA_HDRLEN};
		unsigned step = NLA_ALIGN(h.nla_len);
		if (step > a.len) break;
		a.data += step;
		a.len -= step;
	}
	return (struct attrs){0};
}

/* Netlink integers are native-endian, not necessarily aligned on MIPS. */
static unsigned long long num(struct attrs a, unsigned type)
{
	struct attrs v = get(a, type);
	unsigned short s;
	unsigned i;
	unsigned long long n;
	switch (v.len) {
	case 1: return *v.data;
	case 2: memcpy(&s, v.data, 2); return s;
	case 4: memcpy(&i, v.data, 4); return i;
	case 8: memcpy(&n, v.data, 8); return n;
	default: return 0;
	}
}

static void parse(int cmd, struct attrs a, struct radio *r)
{
	if (cmd == NL80211_CMD_GET_STATION) {
		struct attrs s = get(a, NL80211_ATTR_STA_INFO);
		struct attrs flags = get(s, NL80211_STA_INFO_STA_FLAGS);
		struct nl80211_sta_flag_update f;
		if (flags.len == sizeof f) {
			memcpy(&f, flags.data, sizeof f);
			if ((f.mask & ~f.set) & (1U << NL80211_STA_FLAG_ASSOCIATED)) return;
		}
		station(r, (signed char)num(s, NL80211_STA_INFO_SIGNAL));
		struct attrs mac = get(a, NL80211_ATTR_MAC);
		if (r->tracked < STATIONS_MAX && mac.len == 6 && get(s, NL80211_STA_INFO_CONNECTED_TIME).len == 4) {
			struct association *sta = &r->assoc[r->tracked++];
			memcpy(sta->mac, mac.data, 6);
			sta->signal = (signed char)num(s, NL80211_STA_INFO_SIGNAL);
			sta->index = r->current_index;
			sta->seconds = num(s, NL80211_STA_INFO_CONNECTED_TIME);
			static const unsigned attr[] = {NL80211_STA_INFO_TX_BYTES64,
				NL80211_STA_INFO_RX_BYTES64, NL80211_STA_INFO_TX_RETRIES,
				NL80211_STA_INFO_TX_FAILED};
			for (unsigned k = 0; k < 4; k++) {
				if (get(s, attr[k]).len != (k < 2 ? 8 : 4)) continue;
				sta->valid |= 1u << k;
				sta->counters[k] = num(s, attr[k]);
			}
		}
		r->tx += num(s, NL80211_STA_INFO_TX_BYTES64);
		r->rx += num(s, NL80211_STA_INFO_RX_BYTES64);
		r->packets += num(s, NL80211_STA_INFO_TX_PACKETS);
		r->retries += num(s, NL80211_STA_INFO_TX_RETRIES);
		r->failed += num(s, NL80211_STA_INFO_TX_FAILED);
		return;
	}
	if (cmd == NL80211_CMD_GET_SURVEY) {
		struct attrs s = get(a, NL80211_ATTR_SURVEY_INFO);
		static const unsigned freq[SURVEY_CHANNELS] = {2412, 2437, 2462, 5180, 5200, 5220, 5240};
		unsigned mhz = num(s, NL80211_SURVEY_INFO_FREQUENCY);
		unsigned long long active = num(s, NL80211_SURVEY_INFO_TIME);
		unsigned long long busy = num(s, NL80211_SURVEY_INFO_TIME_BUSY);
		if (active >= SURVEY_MIN_MS && busy <= active && get(s, NL80211_SURVEY_INFO_TIME_BUSY).data)
			for (unsigned i = 0; i < sizeof freq / sizeof *freq; i++)
				if (mhz == freq[i]) r->survey[i] = 1 + (unsigned)(100.0 * busy / active);
		if (!get(s, NL80211_SURVEY_INFO_IN_USE).data || mhz != r->freq) return;
		r->noise = (signed char)num(s, NL80211_SURVEY_INFO_NOISE);
		r->active = num(s, NL80211_SURVEY_INFO_TIME);
		r->busy = num(s, NL80211_SURVEY_INFO_TIME_BUSY);
		r->has_busy = get(s, NL80211_SURVEY_INFO_TIME_BUSY).len == 8 &&
			      get(s, NL80211_SURVEY_INFO_TIME).len == 8;
		return;
	}
	if (get(a, NL80211_ATTR_WIPHY).len != 4) return;
	unsigned id = num(a, NL80211_ATTR_WIPHY);
	if (id >= 2) return;
	r += id;
	if (cmd == NL80211_CMD_GET_WIPHY) {
		struct attrs bands = get(a, NL80211_ATTR_WIPHY_BANDS);
		for (unsigned i=0; i<=NL80211_BAND_5GHZ; i++) {
			struct attrs band = get(bands, i);
			/* Split dumps also contain frequency-only fragments. */
			struct attrs ht = get(band, NL80211_BAND_ATTR_HT_CAPA);
			struct attrs vht = get(band, NL80211_BAND_ATTR_VHT_CAPA);
			if (ht.len != 2 && vht.len != 4) continue;
			r->has_caps = 1;
			if (num(band, NL80211_BAND_ATTR_HT_CAPA) & HT_CAP_WIDTH_40) r->caps |= CAP_HT40;
			if (get(band, NL80211_BAND_ATTR_VHT_CAPA).len == 4) r->caps |= CAP_VHT;
		}
		if (get(bands, NL80211_BAND_2GHZ).data) r->bands |= RADIO_2GHZ;
		if (get(bands, NL80211_BAND_5GHZ).data) r->bands |= RADIO_5GHZ;
	} else if (num(a, NL80211_ATTR_IFTYPE) == NL80211_IFTYPE_AP) {
		if (r->n == BSS_MAX) { r->health = DEGRADED; return; }
		struct bss *b = &r->bss[r->n++];
		b->index = num(a, NL80211_ATTR_IFINDEX);
		b->freq = num(a, NL80211_ATTR_WIPHY_FREQ);
		b->has_power = get(a, NL80211_ATTR_WIPHY_TX_POWER_LEVEL).len == 4;
		b->power = (int32_t)num(a, NL80211_ATTR_WIPHY_TX_POWER_LEVEL);
		if (get(a, NL80211_ATTR_CHANNEL_WIDTH).len == 4)
			switch (num(a, NL80211_ATTR_CHANNEL_WIDTH)) {
			case NL80211_CHAN_WIDTH_20_NOHT:
			case NL80211_CHAN_WIDTH_20: b->width=20; break;
			case NL80211_CHAN_WIDTH_40: b->width=40; break;
			case NL80211_CHAN_WIDTH_80: b->width=80; break;
			case NL80211_CHAN_WIDTH_160: b->width=160; break;
			}
		if (b->freq >= 2412 && b->freq <= 2484) r->bands |= RADIO_2GHZ;
		if (b->freq >= 5000 && b->freq < 5900) r->bands |= RADIO_5GHZ;
		struct attrs ssid = get(a, NL80211_ATTR_SSID);
		if (ssid.len && ssid.len <= sizeof b->ssid)
			memcpy(b->ssid, ssid.data, b->len = ssid.len);
	}
}

static int mlme_group(struct attrs a)
{
	struct attrs groups = get(a, CTRL_ATTR_MCAST_GROUPS);
	while (groups.len >= NLA_HDRLEN) {
		struct nlattr h;
		memcpy(&h, groups.data, sizeof h);
		unsigned step = NLA_ALIGN(h.nla_len);
		if (h.nla_len < NLA_HDRLEN || step > groups.len) break;
		struct attrs group = {groups.data + NLA_HDRLEN, h.nla_len - NLA_HDRLEN};
		struct attrs name = get(group, CTRL_ATTR_MCAST_GRP_NAME);
		if (name.len == 5 && !memcmp(name.data, "mlme", 5))
			return num(group, CTRL_ATTR_MCAST_GRP_ID);
		groups.data += step;
		groups.len -= step;
	}
	return -1;
}

static int query(int fd, int family, int cmd, unsigned index, struct radio *r)
{
	static unsigned seq;
	struct {
		struct nlmsghdr h;
		struct genlmsghdr g;
		struct nlattr attr;
		char value[8];
	} q = {
		.h = {.nlmsg_type = family, .nlmsg_flags = NLM_F_REQUEST, .nlmsg_seq = ++seq,
		      .nlmsg_len = NLMSG_HDRLEN + GENL_HDRLEN},
		.g = {.cmd = cmd, .version = 1}
	};
	if (family == GENL_ID_CTRL) {
		q.attr.nla_type = CTRL_ATTR_FAMILY_NAME;
		memcpy(q.value, "nl80211", 8);
		q.attr.nla_len = NLA_HDRLEN + 8;
	} else {
		q.h.nlmsg_flags |= NLM_F_DUMP;
		if (cmd == NL80211_CMD_GET_WIPHY) {
			q.attr.nla_type = NL80211_ATTR_SPLIT_WIPHY_DUMP;
			q.attr.nla_len = NLA_HDRLEN;
		} else if (index) {
			q.attr.nla_type = NL80211_ATTR_IFINDEX;
			memcpy(q.value, &index, 4);
			q.attr.nla_len = NLA_HDRLEN + 4;
		}
	}
	q.h.nlmsg_len += q.attr.nla_len;
	struct sockaddr_nl kernel = {.nl_family = AF_NETLINK};
	if (sendto(fd, &q, q.h.nlmsg_len, 0, (void *)&kernel, sizeof kernel) < 0) return -1;
	for (;;) {
		_Alignas(struct nlmsghdr) unsigned char buf[32768];
		int len = recv(fd, buf, sizeof buf, MSG_TRUNC);
		if (len <= 0 || len > (int)sizeof buf) return -1;
		for (struct nlmsghdr *h = (void *)buf; len > 0 && NLMSG_OK(h, (unsigned)len);
		     h = NLMSG_NEXT(h, len)) {
			if (h->nlmsg_seq != seq) continue;
			if (h->nlmsg_flags & NLM_F_DUMP_INTR) return -1;
			if (h->nlmsg_type == NLMSG_DONE) {
				int err = 0;
				if (h->nlmsg_len >= NLMSG_LENGTH(4)) memcpy(&err, NLMSG_DATA(h), 4);
				return err;
			}
			if (h->nlmsg_type != family || h->nlmsg_len < NLMSG_LENGTH(GENL_HDRLEN)) return -1;
			struct attrs a = {(unsigned char *)NLMSG_DATA(h) + GENL_HDRLEN,
					  h->nlmsg_len - NLMSG_LENGTH(GENL_HDRLEN)};
			if (family == GENL_ID_CTRL) {
				if (index) return mlme_group(a);
				return num(a, CTRL_ATTR_FAMILY_ID);
			}
			parse(cmd, a, r);
		}
	}
}

int station_watch(void)
{
	int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
	if (fd < 0) return -1;
	struct timeval tv = {.tv_sec = 1};
	if (!setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv)) {
		int group = query(fd, GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 1, NULL);
		if (group > 0 && !setsockopt(fd, SOL_NETLINK, NETLINK_ADD_MEMBERSHIP,
					    &group, sizeof group)) return fd;
	}
	close(fd);
	return -1;
}

/* Notifications only wake the sampler; never forward event payloads. */
int station_changed(int fd)
{
	_Alignas(struct nlmsghdr) unsigned char buf[8192];
	int len = recv(fd, buf, sizeof buf, MSG_DONTWAIT);
	if (len <= 0) return -1;
	for (struct nlmsghdr *h = (void *)buf; len > 0 && NLMSG_OK(h, (unsigned)len);
	     h = NLMSG_NEXT(h, len)) {
		if (h->nlmsg_len < NLMSG_LENGTH(GENL_HDRLEN)) continue;
		struct genlmsghdr *g = NLMSG_DATA(h);
		if (g->cmd == NL80211_CMD_NEW_STATION || g->cmd == NL80211_CMD_DEL_STATION)
			return 1;
	}
	return 0;
}

void collect(struct radio radios[2])
{
	memset(radios, 0, 2 * sizeof *radios);
	int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
	if (fd < 0) return;
	struct timeval tv = {.tv_sec = 1};
	if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv)) goto done;
	int family = query(fd, GENL_ID_CTRL, CTRL_CMD_GETFAMILY, 0, NULL);
	if (family <= 0) goto done;
	if (query(fd, family, NL80211_CMD_GET_WIPHY, 0, radios)) {
		/* Never publish fragments from a failed or interrupted dump. */
		memset(radios, 0, 2 * sizeof *radios);
		goto done;
	}
	if (query(fd, family, NL80211_CMD_GET_INTERFACE, 0, radios)) goto done;
	for (struct radio *r = radios; r < radios + 2; r++) {
		if (r->health != DEGRADED) r->health = r->n ? UP : DOWN;
		for (unsigned i = 0; i < r->n; i++) {
			struct bss *b = &r->bss[i];
			unsigned before = r->clients;
			r->current_index = b->index;
			if (!b->freq || !b->index ||
			    query(fd, family, NL80211_CMD_GET_STATION, b->index, r)) {
				r->health = DEGRADED;
				continue;
			}
			b->clients = r->clients - before;
			r->freq = b->freq;
			r->channel = b->freq == 2484 ? 14 :
				(b->freq - (b->freq < 3000 ? 2407 : 5000)) / 5;
			if (!i) query(fd, family, NL80211_CMD_GET_SURVEY, b->index, r);
		}
	}
done:
	close(fd);
}
