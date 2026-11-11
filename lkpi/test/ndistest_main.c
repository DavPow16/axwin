/*
 * Host test of the miniport's Linux side (kernel/ndis/wlan.c), driven
 * through axw.h the way miniport.c drives it, against mac80211_hwsim:
 * wlan0 is the station under test, wlan1 an AP run by hwsim_ap.c.
 *
 *   scan -> connect (open) -> data both ways -> CCMP and TKIP pairwise
 *   keys (software crypto through the crypto API shim) -> data both ways
 *   -> disconnect -> teardown without leaks
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "lkpi/os.h"
#include "../../kernel/ndis/axw.h"

extern int lkpi_test_live_allocs, lkpi_test_track;
extern void lkpi_test_dump_leaks(void);
extern int hwsim_ap_ready, hwsim_ap_assocs;
extern unsigned char hwsim_ap_addr[6];
extern int hwsim_ap_start_5ghz(void);
extern int hwsim_sta_recreate(const char *name);
extern int hwsim_ap_add_second(void);
extern int hwsim_ap_set_txpower(int which, int dbm);
extern int hwsim_ap_stop_second(void);
extern unsigned char hwsim_ap2_addr[6];
extern volatile int hwsim_ap_mute, hwsim_ap_auths;
extern int hwsim_ap_add_key(const unsigned char *sta, unsigned int cipher, const unsigned char *key, int len);
extern int axw_bind_ifname(struct axw_adapter *a, const char *ifname, unsigned int timeout_ms);

struct host {
	const char *name;
	volatile int link;
	volatile int link_events;
	volatile int got;		/* test frames received */
	unsigned char payload[64];
};

static void h_rx(void *host, const void *frame, unsigned int len)
{
	struct host *h = host;
	const unsigned char *f = frame;

	/* our test frames: ethertype 0x88b5 (local experimental) */
	if (len >= 14 + 8 && f[12] == 0x88 && f[13] == 0xb5) {
		memcpy(h->payload, f + 14, len - 14 < sizeof(h->payload) ? len - 14 : sizeof(h->payload));
		__atomic_add_fetch(&h->got, 1, __ATOMIC_SEQ_CST);
	}
}

static void h_link(void *host, int up)
{
	struct host *h = host;

	h->link = up;
	__atomic_add_fetch(&h->link_events, 1, __ATOMIC_SEQ_CST);
	fprintf(stderr, "ndistest: %s link %s\n", h->name, up ? "UP" : "down");
}

static const struct axw_host_ops ops = { .rx = h_rx, .link = h_link };

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "ndistest: CHECK failed line %d: %s\n", __LINE__, #c); failures++; } } while (0)

static int wait_for(volatile int *v, int want, int ms)
{
	while (ms > 0 && __atomic_load_n(v, __ATOMIC_SEQ_CST) < want) {
		usleep(20000);
		ms -= 20;
	}
	return __atomic_load_n(v, __ATOMIC_SEQ_CST) >= want;
}

static void send_test(struct axw_adapter *from, const unsigned char *src, const unsigned char *dst,
		      const char *text)
{
	void *pkt, *data;
	unsigned char *p;

	pkt = axw_tx_alloc(from, 14 + 32, &data);
	if (!pkt) {
		fprintf(stderr, "ndistest: tx_alloc failed\n");
		failures++;
		return;
	}
	p = data;
	memcpy(p, dst, 6);
	memcpy(p + 6, src, 6);
	p[12] = 0x88;
	p[13] = 0xb5;
	memset(p + 14, 0, 32);
	strncpy((char *)p + 14, text, 31);
	axw_tx_send(from, pkt);
}

/* frame from station to AP and back */
/* WZC after a media disconnect: set the SSID again once the adapter takes it */
static int wzc_reconnect(struct axw_adapter *sta, const struct axw_connect *c)
{
	int i;

	for (i = 0; i < 100; i++) {
		if (axw_connect(sta, c) == 0)
			return 1;
		usleep(50000);
	}
	return 0;
}

static void ping_pong(struct axw_adapter *sta, struct host *hs, const unsigned char *sta_mac,
		      struct axw_adapter *ap, struct host *ha, const unsigned char *ap_mac, const char *tag)
{
	int a0 = ha->got, s0 = hs->got;
	char msg[32];

	snprintf(msg, sizeof(msg), "to-ap %s", tag);
	send_test(sta, sta_mac, ap_mac, msg);
	CHECK(wait_for(&ha->got, a0 + 1, 2000));
	CHECK(!strcmp((char *)ha->payload, msg));
	snprintf(msg, sizeof(msg), "to-sta %s", tag);
	send_test(ap, ap_mac, sta_mac, msg);
	CHECK(wait_for(&hs->got, s0 + 1, 2000));
	CHECK(!strcmp((char *)hs->payload, msg));
	fprintf(stderr, "ndistest: data %s: to AP %s, to station %s\n", tag,
		ha->got > a0 ? "ok" : "LOST", hs->got > s0 ? "ok" : "LOST");
}

int main(void)
{
	static struct host hs = { .name = "station" }, ha = { .name = "ap" };
	struct axw_adapter *sta, *ap;
	unsigned char sta_mac[6], ap_mac[6], perm[6];
	struct axw_link link;
	struct axw_connect c;
	struct axw_key k;
	struct axw_bss_list *l;
	unsigned char req[256], resp[256];
	axw_u32 req_len, resp_len;
	axw_u16 capab, status, aid;
	int before, leaked, i, found = 0;
	/* PTK layout as NDIS gives it: TK, auth->supp MIC key, supp->auth MIC key */
	static const unsigned char ptk_tkip[32] = {
		1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
		0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8,
		0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8 };
	static const unsigned char tk_ccmp[16] = {
		0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, 0xfe, 1, 3, 5, 7, 9, 11, 13, 15 };

	if (!getenv("LKPI_FW_DIR"))
		setenv("LKPI_FW_DIR", NDISTEST_FW_DIR, 0);	/* regulatory.db */
	before = lkpi_test_live_allocs;
	lkpi_test_track = 1;
	if (lkpi_init()) {
		fprintf(stderr, "ndistest: lkpi_init failed\n");
		return 2;
	}
	CHECK(hwsim_ap_ready == 1);

	sta = axw_create(&hs, &ops);
	ap = axw_create(&ha, &ops);
	CHECK(sta && ap);
	CHECK(axw_bind_ifname(sta, "wlan0", 5000) == 0);
	CHECK(axw_bind_ifname(ap, "wlan1", 5000) == 0);
	axw_get_mac(sta, sta_mac, perm);
	axw_get_mac(ap, ap_mac, perm);

	/* the scan axw_bind started */
	for (i = 0; i < 100 && !found; i++) {
		usleep(100000);
		l = axw_bss_get(sta);
		if (l) {
			unsigned int j;

			for (j = 0; j < l->count; j++)
				if (l->bss[j].ssid_len == 6 && !memcmp(l->bss[j].ssid, "axtest", 6))
					found = 1;
			axw_bss_put(l);
		}
	}
	CHECK(found);

	memset(&c, 0, sizeof(c));
	c.ssid = (const axw_u8 *)"axtest";
	c.ssid_len = 6;
	c.auth = AXW_AUTH_OPEN;
	c.enc = AXW_ENC_NONE;
	CHECK(axw_connect(sta, &c) == 0);
	CHECK(wait_for(&hs.link, 1, 5000));
	axw_get_link(sta, &link);
	CHECK(link.connected && !memcmp(link.bssid, hwsim_ap_addr, 6) && link.freq_mhz == 2412);
	CHECK(link.ssid_len == 6 && !memcmp(link.ssid, "axtest", 6));
	req_len = sizeof(req);
	resp_len = sizeof(resp);
	axw_get_assoc_ies(sta, req, &req_len, resp, &resp_len, &capab, &status, &aid);
	CHECK(req_len > 0 && resp_len > 0 && req[0] == 0 /* SSID first */);

	ping_pong(sta, &hs, sta_mac, ap, &ha, ap_mac, "open");

	/* CCMP: AP side through nl80211, station side as WZC would (OID_802_11_ADD_KEY) */
	CHECK(hwsim_ap_add_key(sta_mac, 0x000fac04, tk_ccmp, 16) == 0);
	memset(&k, 0, sizeof(k));
	k.index = 0;
	k.pairwise = 1;
	k.tx = 1;
	k.bssid = hwsim_ap_addr;
	k.key = tk_ccmp;
	k.key_len = 16;
	k.enc = AXW_ENC_AES;
	CHECK(axw_add_key(sta, &k) == 0);
	ping_pong(sta, &hs, sta_mac, ap, &ha, ap_mac, "ccmp");

	/* a pairwise key keeps its cipher: reassociate before trying TKIP */
	CHECK(axw_connect(sta, &c) == 0);
	CHECK(wait_for(&hs.link_events, 3, 5000) && hs.link);
	/* TKIP: the AP takes the PTK as is; the station gets the NDIS layout */
	CHECK(hwsim_ap_add_key(sta_mac, 0x000fac02, ptk_tkip, 32) == 0);
	k.key = ptk_tkip;
	k.key_len = 32;
	k.enc = AXW_ENC_TKIP;
	CHECK(axw_add_key(sta, &k) == 0);
	ping_pong(sta, &hs, sta_mac, ap, &ha, ap_mac, "tkip");

	CHECK(axw_disconnect(sta) == 0);
	CHECK(wait_for(&hs.link_events, 4, 2000) && !hs.link);

	/* channel width limit (adapter property) against a 5 GHz 80 MHz AP;
	 * limits only tighten, so loosest first */
	CHECK(hwsim_ap_start_5ghz() == 0);

	/* wireless mode (802.11 generation) against the 802.11ac 80 MHz AP */
	{
		static const struct { axw_u32 mode, expect; } pt[] = { { AXW_PHY_N, 40 }, { AXW_PHY_LEGACY, 20 } };

		for (i = 0; i < 2; i++) {
			struct axw_config cfg = { 0 };
			int ev = hs.link_events;

			cfg.phy_mode = pt[i].mode;
			axw_set_config(sta, &cfg);
			memset(&c, 0, sizeof(c));
			c.ssid = (const axw_u8 *)"axtest5";
			c.ssid_len = 7;
			c.auth = AXW_AUTH_OPEN;
			c.enc = AXW_ENC_NONE;
			CHECK(axw_connect(sta, &c) == 0);
			CHECK(wait_for(&hs.link_events, ev + 1, 10000) && hs.link);
			axw_get_link(sta, &link);
			fprintf(stderr, "ndistest: wireless mode %u: %u MHz wide\n", pt[i].mode, link.width_mhz);
			CHECK(link.width_mhz == pt[i].expect);
			CHECK(axw_disconnect(sta) == 0);
			CHECK(wait_for(&hs.link_events, ev + 2, 2000) && !hs.link);
		}
	}
	{
		static const struct { axw_u32 limit, expect; } wt[] = { { 0, 80 }, { 40, 40 }, { 20, 20 } };

		for (i = 0; i < 3; i++) {
			struct axw_config cfg = { 0, wt[i].limit };
			int ev = hs.link_events;

			axw_set_config(sta, &cfg);
			memset(&c, 0, sizeof(c));
			c.ssid = (const axw_u8 *)"axtest5";
			c.ssid_len = 7;
			c.auth = AXW_AUTH_OPEN;
			c.enc = AXW_ENC_NONE;
			CHECK(axw_connect(sta, &c) == 0);
			CHECK(wait_for(&hs.link_events, ev + 1, 10000) && hs.link);
			axw_get_link(sta, &link);
			fprintf(stderr, "ndistest: 5 GHz, limit %u: connected at %u MHz, %u MHz wide\n",
				wt[i].limit, link.freq_mhz, link.width_mhz);
			CHECK(link.freq_mhz == 5180 && link.width_mhz == wt[i].expect);
			CHECK(axw_disconnect(sta) == 0);
			CHECK(wait_for(&hs.link_events, ev + 2, 2000) && !hs.link);
		}
	}

	/* an AP that does not answer: the connect is retried (here on the
	 * same AP, the only one), three attempts in all, then given up */
	{
		int a0, a1;

		hwsim_ap_mute = 1;
		a0 = hwsim_ap_auths;
		CHECK(axw_connect(sta, &c) == 0);
		for (i = 0; i < 150 && hwsim_ap_auths - a0 < 9; i++)
			usleep(100000);
		usleep(2000000);	/* nothing more after the third */
		a1 = hwsim_ap_auths - a0;
		fprintf(stderr, "ndistest: silent AP: %d authentication frame(s) in 3 attempts\n", a1);
		CHECK(a1 == 9 && !hs.link);
		hwsim_ap_mute = 0;
	}

	/* the card's interface goes away and comes back (card reset, standby):
	 * the adapter reports the link down and reopens it; Windows (here the
	 * test, like WZC) connects again */
	{
		int ev;

		CHECK(axw_connect(sta, &c) == 0);
		CHECK(wait_for(&hs.link, 1, 10000));
		ping_pong(sta, &hs, sta_mac, ap, &ha, ap_mac, "before reset");
		ev = hs.link_events;
		CHECK(hwsim_sta_recreate("wlan0") == 0);
		CHECK(wait_for(&hs.link_events, ev + 1, 5000) && !hs.link);
		CHECK(wzc_reconnect(sta, &c));
		CHECK(wait_for(&hs.link_events, ev + 2, 10000) && hs.link);
		axw_get_link(sta, &link);
		fprintf(stderr, "ndistest: interface re-created: reconnected at %u MHz\n", link.freq_mhz);
		ping_pong(sta, &hs, sta_mac, ap, &ha, ap_mac, "after reset");

		/* standby: leave, interface goes, comes back on resume */
		ev = hs.link_events;
		axw_suspend(sta);
		CHECK(wait_for(&hs.link_events, ev + 1, 2000) && !hs.link);
		CHECK(hwsim_sta_recreate("wlan0") == 0);
		CHECK(wzc_reconnect(sta, &c));
		CHECK(wait_for(&hs.link_events, ev + 2, 10000) && hs.link);
		ping_pong(sta, &hs, sta_mac, ap, &ha, ap_mac, "after resume");
		CHECK(axw_disconnect(sta) == 0);
		CHECK(wait_for(&hs.link_events, ev + 3, 2000) && !hs.link);
	}

	/* roaming: a second AP of the network; the first one fades, the
	 * station moves without Windows seeing the link go down */
	{
		struct axw_config cfg = { 0 };
		int ev, i;

		CHECK(hwsim_ap_add_second() == 0);
		CHECK(hwsim_ap_set_txpower(0, 20) == 0);	/* about -30 dBm */
		CHECK(hwsim_ap_set_txpower(1, 0) == 0);		/* about -50 dBm */
		cfg.roam_trigger_dbm = -40;
		cfg.roam_delta_db = 8;
		axw_set_config(sta, &cfg);
		usleep(500000);
		axw_scan(sta, NULL, 0);
		usleep(3000000);
		ev = hs.link_events;
		CHECK(axw_connect(sta, &c) == 0);
		CHECK(wait_for(&hs.link_events, ev + 1, 10000) && hs.link);
		axw_get_link(sta, &link);
		CHECK(!memcmp(link.bssid, hwsim_ap_addr, 6));
		CHECK(hwsim_ap_set_txpower(0, 0) == 0);
		CHECK(hwsim_ap_set_txpower(1, 20) == 0);
		for (i = 0; i < 300; i++) {
			axw_get_link(sta, &link);
			if (link.connected && !memcmp(link.bssid, hwsim_ap2_addr, 6))
				break;
			usleep(100000);
		}
		fprintf(stderr, "ndistest: roaming: on %s after %d.%d s, %d link event(s), link %s\n",
			!memcmp(link.bssid, hwsim_ap2_addr, 6) ? "the second AP" : "THE FIRST AP",
			i / 10, i % 10, hs.link_events - ev, hs.link ? "up" : "down");
		CHECK(!memcmp(link.bssid, hwsim_ap2_addr, 6) && hs.link);
		CHECK(hs.link_events == ev + 2);	/* up, up (roamed): no down */
		CHECK(axw_disconnect(sta) == 0);
		CHECK(wait_for(&hs.link_events, ev + 3, 2000) && !hs.link);
		/* back to the first AP alone (the data tests use it) */
		CHECK(hwsim_ap_set_txpower(0, 20) == 0);
		CHECK(hwsim_ap_stop_second() == 0);
		usleep(500000);
		axw_scan(sta, NULL, 0);
		usleep(3000000);
	}

	/* network address and transmit power: applied when the interface opens */
	{
		static const unsigned char na[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
		unsigned char cur[6], perm[6];
		struct axw_config cfg = { 0 };
		int ev = hs.link_events;

		cfg.max_width_5g = 20;
		cfg.txpower_dbm = 11;
		cfg.have_mac = 1;
		memcpy(cfg.mac, na, 6);
		axw_set_config(sta, &cfg);
		CHECK(hwsim_sta_recreate("wlan0") == 0);
		CHECK(wzc_reconnect(sta, &c));
		CHECK(wait_for(&hs.link_events, ev + 1, 10000) && hs.link);
		axw_get_mac(sta, cur, perm);
		axw_get_link(sta, &link);
		fprintf(stderr, "ndistest: network address %02x:%02x:%02x:%02x:%02x:%02x, tx power %d dBm\n",
			cur[0], cur[1], cur[2], cur[3], cur[4], cur[5], link.txpower_dbm);
		CHECK(!memcmp(cur, na, 6) && link.txpower_dbm == 11);
		ping_pong(sta, &hs, na, ap, &ha, ap_mac, "new address");
		CHECK(axw_disconnect(sta) == 0);
		CHECK(wait_for(&hs.link_events, ev + 2, 2000) && !hs.link);

		/* wireless bands: 2.4 GHz only, the 5 GHz AP is out of reach */
		cfg.bands = AXW_BANDS_2G;
		axw_set_config(sta, &cfg);
		CHECK(axw_connect(sta, &c) == 0);
		usleep(4000000);
		fprintf(stderr, "ndistest: 2.4 GHz only: %s\n", hs.link ? "CONNECTED (bad)" : "not connected");
		CHECK(!hs.link);
		axw_disconnect(sta);
	}

	axw_unbind(sta);
	axw_unbind(ap);
	axw_destroy(sta);
	axw_destroy(ap);
	lkpi_exit();
	usleep(200000);
	leaked = lkpi_test_live_allocs - before;
	if (leaked)
		lkpi_test_dump_leaks();
	CHECK(!leaked);
	fprintf(stderr, "ndistest: %d association(s), %d allocation(s) not freed: %s\n",
		hwsim_ap_assocs, leaked, failures ? "FAIL" : "PASS");
	fflush(stderr);
	_exit(failures ? 1 : 0);
}
