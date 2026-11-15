/*
 * axwin.sys: NDIS 5.1 wireless miniport (Windows XP and later).
 *
 * Windows side: NDIS entry points, PCI resources and the interrupt for
 * lkpi, packet conversion, and the 802.11 OIDs that Wireless Zero
 * Configuration uses. The station logic is on the Linux side (wlan.c),
 * reached through axw.h. No Linux headers here.
 *
 * The adapter presents itself as 802.3 with NdisPhysicalMediumWirelessLan,
 * which is what NDIS 5.1 wireless drivers do.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include "axndis.h"
#include <lkpi/os.h>
#include "axw.h"
#include "iwlparams.h"

#define AXN_TAG			0x6e777861u	/* 'axwn' */
#define AXN_MAX_FRAME		1514
#define AXN_MAX_MCAST		32
#define AXN_BIND_TIMEOUT_MS	30000
#define AXN_RX_POOL		64

#define AXN_LOG(fmt, ...) DbgPrintEx(DPFLTR_IHVNETWORK_ID, DPFLTR_ERROR_LEVEL, "axwin: " fmt, ##__VA_ARGS__)

struct axn_adapter {
	NDIS_HANDLE		handle;		/* MiniportAdapterHandle */
	PDEVICE_OBJECT		pdo, fdo, next;

	/*
	 * Interrupt, through NDIS (NdisMQueryAdapterResources gives raw
	 * resources, which IoConnectInterrupt cannot take). NDIS writes the
	 * NDIS_MINIPORT_INTERRUPT; the padding guards against a larger real
	 * layout than mingw's header describes.
	 */
	NDIS_MINIPORT_INTERRUPT	nint;
	UCHAR			nint_pad[64];
	BOOLEAN			nint_registered;
	ULONG			int_vector, int_level;
	NDIS_INTERRUPT_MODE	int_mode;
	BOOLEAN			int_shared, have_int;
	lkpi_os_isr_fn		isr;
	void			*isr_ctx;

	void			*pdev;		/* struct pci_dev * */
	struct axw_adapter	*ax;
	NDIS_HANDLE		pkt_pool, buf_pool;

	/* NDIS state */
	ULONG			packet_filter;
	ULONG			lookahead;
	UCHAR			mcast[AXN_MAX_MCAST][6];
	ULONG			mcast_count;
	volatile LONG		connected;

	/* 802.11 settings from WZC */
	NDIS_802_11_AUTHENTICATION_MODE	auth;
	NDIS_802_11_ENCRYPTION_STATUS	enc;
	NDIS_802_11_PRIVACY_FILTER	privacy_filter;
	NDIS_802_11_SSID	desired_ssid;
	UCHAR			desired_bssid[6];
	BOOLEAN			have_bssid;
	BOOLEAN			powered_down;	/* D1-D3: card unbound */
	BOOLEAN			no_link_pm;	/* Advanced: PCIe link power saving off */
	ULONG			keys;		/* keys installed since last disassociation */

	/* the one pending set request (NDIS 5 sends one at a time) */
	NDIS_WORK_ITEM		work;
	NDIS_OID		req_oid;
	UCHAR			req_buf[512];
	ULONG			req_len;
};

/* ------------------------------------------------------------------ */
/* lkpi glue: config space, interrupt                                  */

static int axn_cfg_read(void *ctx, unsigned int off, void *buf, unsigned int len)
{
	struct axn_adapter *ad = ctx;

	return (int)NdisReadPciSlotInformation(ad->handle, 0, off, buf, len);
}

static int axn_cfg_write(void *ctx, unsigned int off, const void *buf, unsigned int len)
{
	struct axn_adapter *ad = ctx;

	return (int)NdisWritePciSlotInformation(ad->handle, 0, off, (PVOID)buf, len);
}

/* MiniportISR: lkpi's handler decides whether the interrupt is ours and
 * schedules its own DPC, so NDIS's HandleInterrupt is not used */
static VOID NTAPI axn_ndis_isr(PBOOLEAN recognized, PBOOLEAN queue_dpc, NDIS_HANDLE ctx)
{
	struct axn_adapter *ad = ctx;

	*queue_dpc = FALSE;
	*recognized = ad->isr && ad->isr(ad->isr_ctx) ? TRUE : FALSE;
}

static VOID NTAPI axn_handle_interrupt(NDIS_HANDLE ctx)
{
	(void)ctx;
}

static int axn_irq_connect(void *ctx, lkpi_os_isr_fn isr, void *isr_ctx)
{
	struct axn_adapter *ad = ctx;
	NDIS_STATUS st;

	if (!ad->have_int)
		return -19;		/* -ENODEV */
	if (ad->nint_registered)
		return -16;		/* -EBUSY */
	ad->isr_ctx = isr_ctx;
	ad->isr = isr;
	NdisZeroMemory(&ad->nint, sizeof(ad->nint));
	st = NdisMRegisterInterrupt(&ad->nint, ad->handle, ad->int_vector, ad->int_level,
				    TRUE, ad->int_shared, ad->int_mode);
	if (st != NDIS_STATUS_SUCCESS) {
		AXN_LOG("NdisMRegisterInterrupt(vector %lu, level %lu) failed 0x%08lx\n",
			ad->int_vector, ad->int_level, st);
		ad->isr = NULL;
		return -5;		/* -EIO */
	}
	ad->nint_registered = TRUE;
	return 0;
}

static void axn_irq_disconnect(void *ctx)
{
	struct axn_adapter *ad = ctx;

	if (ad->nint_registered) {
		NdisMDeregisterInterrupt(&ad->nint);
		ad->nint_registered = FALSE;
	}
	ad->isr = NULL;
}

struct axn_sync_arg {
	lkpi_os_cb fn;
	void *arg;
};

static BOOLEAN NTAPI axn_sync_cb(PVOID ctx)
{
	struct axn_sync_arg *s = ctx;

	s->fn(s->arg);
	return TRUE;
}

static void axn_irq_sync(void *ctx, lkpi_os_cb fn, void *arg)
{
	struct axn_adapter *ad = ctx;
	struct axn_sync_arg s = { fn, arg };

	if (ad->nint_registered)
		NdisMSynchronizeWithInterrupt(&ad->nint, (PVOID)axn_sync_cb, &s);
	else
		fn(arg);
}

/* which BAR is this (translated == raw on x86) memory range? */
static int axn_bar_index(struct axn_adapter *ad, ULONGLONG start)
{
	int i;

	for (i = 0; i < 6; i++) {
		ULONG bar = 0, hi = 0;
		ULONGLONG base;

		if (axn_cfg_read(ad, 0x10 + i * 4, &bar, 4) != 4 || (bar & 1))
			continue;
		base = bar & ~0xfULL;
		if ((bar & 0x6) == 0x4 && i < 5) {
			axn_cfg_read(ad, 0x10 + (i + 1) * 4, &hi, 4);
			base |= (ULONGLONG)hi << 32;
		}
		if (base == start)
			return i;
		if ((bar & 0x6) == 0x4)
			i++;
	}
	return -1;
}

/* ------------------------------------------------------------------ */
/* calls from the Linux side                                           */

static void axn_host_rx(void *host, const void *frame, unsigned int len)
{
	struct axn_adapter *ad = host;
	PNDIS_PACKET pkt;
	PNDIS_BUFFER buf;
	NDIS_STATUS st;
	KIRQL old = PASSIVE_LEVEL;
	BOOLEAN raised = FALSE;

	if (!ad->packet_filter || len < 14 || len > AXN_MAX_FRAME + 4)
		return;
	if (KeGetCurrentIrql() < DISPATCH_LEVEL) {
		KeRaiseIrql(DISPATCH_LEVEL, &old);
		raised = TRUE;
	}
	NdisAllocatePacket(&st, &pkt, ad->pkt_pool);
	if (st != NDIS_STATUS_SUCCESS)
		goto out;
	NdisAllocateBuffer(&st, &buf, ad->buf_pool, (PVOID)frame, len);
	if (st != NDIS_STATUS_SUCCESS) {
		NdisFreePacket(pkt);
		goto out;
	}
	NdisChainBufferAtFront(pkt, buf);
	NDIS_SET_PACKET_HEADER_SIZE(pkt, 14);
	/* RESOURCES: protocols copy now, so the frame may go away on return */
	NDIS_SET_PACKET_STATUS(pkt, NDIS_STATUS_RESOURCES);
	NdisMIndicateReceivePacket(ad->handle, &pkt, 1);
	NdisUnchainBufferAtFront(pkt, &buf);
	NdisFreeBuffer(buf);
	NdisFreePacket(pkt);
out:
	if (raised)
		KeLowerIrql(old);
}

static void axn_host_link(void *host, int up)
{
	struct axn_adapter *ad = host;
	KIRQL old;

	LONG was = InterlockedExchange(&ad->connected, up ? 1 : 0);

	/* connected while connected: roamed to another AP, keys start over */
	if (!up || was)
		ad->keys = 0;
	AXN_LOG("media %s\n", up ? (was ? "connected (roamed)" : "connected") : "disconnected");
	/* indicate at DISPATCH_LEVEL, as a DPC-driven miniport would */
	KeRaiseIrql(DISPATCH_LEVEL, &old);
	NdisMIndicateStatus(ad->handle, up ? NDIS_STATUS_MEDIA_CONNECT : NDIS_STATUS_MEDIA_DISCONNECT,
			    NULL, 0);
	NdisMIndicateStatusComplete(ad->handle);
	KeLowerIrql(old);
}

static const struct axw_host_ops axn_host_ops = {
	.rx = axn_host_rx,
	.link = axn_host_link,
};

/* ------------------------------------------------------------------ */
/* query                                                               */

static const NDIS_OID axn_oids[] = {
	OID_GEN_SUPPORTED_LIST, OID_GEN_HARDWARE_STATUS, OID_GEN_MEDIA_SUPPORTED,
	OID_GEN_MEDIA_IN_USE, OID_GEN_PHYSICAL_MEDIUM, OID_GEN_MAXIMUM_LOOKAHEAD,
	OID_GEN_MAXIMUM_FRAME_SIZE, OID_GEN_LINK_SPEED, OID_GEN_TRANSMIT_BUFFER_SPACE,
	OID_GEN_RECEIVE_BUFFER_SPACE, OID_GEN_TRANSMIT_BLOCK_SIZE, OID_GEN_RECEIVE_BLOCK_SIZE,
	OID_GEN_VENDOR_ID, OID_GEN_VENDOR_DESCRIPTION, OID_GEN_VENDOR_DRIVER_VERSION,
	OID_GEN_CURRENT_PACKET_FILTER, OID_GEN_CURRENT_LOOKAHEAD, OID_GEN_DRIVER_VERSION,
	OID_GEN_MAXIMUM_TOTAL_SIZE, OID_GEN_MAC_OPTIONS, OID_GEN_MEDIA_CONNECT_STATUS,
	OID_GEN_MAXIMUM_SEND_PACKETS, OID_GEN_XMIT_OK, OID_GEN_RCV_OK, OID_GEN_XMIT_ERROR,
	OID_GEN_RCV_ERROR, OID_GEN_RCV_NO_BUFFER,
	OID_802_3_PERMANENT_ADDRESS, OID_802_3_CURRENT_ADDRESS, OID_802_3_MULTICAST_LIST,
	OID_802_3_MAXIMUM_LIST_SIZE, OID_802_3_RCV_ERROR_ALIGNMENT,
	OID_802_3_XMIT_ONE_COLLISION, OID_802_3_XMIT_MORE_COLLISIONS,
	OID_802_11_BSSID, OID_802_11_SSID, OID_802_11_NETWORK_TYPES_SUPPORTED,
	OID_802_11_NETWORK_TYPE_IN_USE, OID_802_11_RSSI, OID_802_11_INFRASTRUCTURE_MODE,
	OID_802_11_FRAGMENTATION_THRESHOLD, OID_802_11_RTS_THRESHOLD,
	OID_802_11_SUPPORTED_RATES, OID_802_11_DESIRED_RATES, OID_802_11_CONFIGURATION,
	OID_802_11_POWER_MODE, OID_802_11_TX_POWER_LEVEL, OID_802_11_BSSID_LIST,
	OID_802_11_BSSID_LIST_SCAN, OID_802_11_AUTHENTICATION_MODE, OID_802_11_ENCRYPTION_STATUS,
	OID_802_11_ADD_WEP, OID_802_11_REMOVE_WEP, OID_802_11_ADD_KEY, OID_802_11_REMOVE_KEY,
	OID_802_11_DISASSOCIATE, OID_802_11_PRIVACY_FILTER, OID_802_11_RELOAD_DEFAULTS,
	OID_802_11_ASSOCIATION_INFORMATION, OID_802_11_CAPABILITY, OID_802_11_PMKID,
	OID_PNP_CAPABILITIES, OID_PNP_QUERY_POWER, OID_PNP_SET_POWER,
};

static const char axn_vendor_desc[] = "axwin Intel Wi-Fi (Linux iwlwifi + mac80211)";

static NDIS_802_11_NETWORK_TYPE axn_net_type(ULONG freq)
{
	return freq > 4000 ? Ndis802_11OFDM5 : Ndis802_11OFDM24;
}

static void axn_rates(const axw_u8 *ies, axw_u32 len, UCHAR *rates, ULONG max)
{
	ULONG n = 0;

	while (len >= 2 && 2u + ies[1] <= len) {
		if (ies[0] == 1 || ies[0] == 50) {	/* supported / extended rates */
			ULONG i;

			for (i = 0; i < ies[1] && n < max; i++)
				rates[n++] = ies[2 + i];
		}
		len -= 2 + ies[1];
		ies += 2 + ies[1];
	}
}

/* OID_802_11_BSSID_LIST: NDIS_802_11_BSSID_LIST_EX from the scan cache */
static NDIS_STATUS axn_query_bssid_list(struct axn_adapter *ad, PVOID buf, ULONG len,
					PULONG written, PULONG needed)
{
	struct axw_bss_list *l = axw_bss_get(ad->ax);
	ULONG need = FIELD_OFFSET(NDIS_802_11_BSSID_LIST_EX, Bssid), i;
	UCHAR *p;

	if (l)
		for (i = 0; i < l->count; i++)
			need += (FIELD_OFFSET(NDIS_WLAN_BSSID_EX, IEs) + sizeof(NDIS_802_11_FIXED_IEs) +
				 l->bss[i].ie_len + 3) & ~3u;
	if (len < need) {
		*needed = need;
		axw_bss_put(l);
		return NDIS_STATUS_INVALID_LENGTH;
	}
	RtlZeroMemory(buf, need);
	((PNDIS_802_11_BSSID_LIST_EX)buf)->NumberOfItems = l ? l->count : 0;
	p = (UCHAR *)buf + FIELD_OFFSET(NDIS_802_11_BSSID_LIST_EX, Bssid);
	for (i = 0; l && i < l->count; i++) {
		const struct axw_bss *b = &l->bss[i];
		PNDIS_WLAN_BSSID_EX e = (PNDIS_WLAN_BSSID_EX)p;
		PNDIS_802_11_FIXED_IEs f;
		ULONG elen = (FIELD_OFFSET(NDIS_WLAN_BSSID_EX, IEs) + sizeof(*f) + b->ie_len + 3) & ~3u;

		e->Length = elen;
		RtlCopyMemory(e->MacAddress, b->bssid, 6);
		e->Ssid.SsidLength = b->ssid_len;
		RtlCopyMemory(e->Ssid.Ssid, b->ssid, b->ssid_len);
		e->Privacy = (b->capability & 0x0010) ? 1 : 0;
		e->Rssi = b->signal_dbm;
		e->NetworkTypeInUse = axn_net_type(b->freq_mhz);
		e->Configuration.Length = sizeof(e->Configuration);
		e->Configuration.BeaconPeriod = b->beacon_interval;
		e->Configuration.DSConfig = b->freq_mhz * 1000;
		e->Configuration.FHConfig.Length = sizeof(e->Configuration.FHConfig);
		e->InfrastructureMode = (b->capability & 0x0001) ? Ndis802_11Infrastructure : Ndis802_11IBSS;
		axn_rates(b->ies, b->ie_len, e->SupportedRates, NDIS_802_11_LENGTH_RATES_EX);
		e->IELength = sizeof(*f) + b->ie_len;
		f = (PNDIS_802_11_FIXED_IEs)e->IEs;
		RtlCopyMemory(f->Timestamp, &b->tsf, 8);
		f->BeaconInterval = b->beacon_interval;
		f->Capabilities = b->capability;
		RtlCopyMemory(e->IEs + sizeof(*f), b->ies, b->ie_len);
		p += elen;
	}
	axw_bss_put(l);
	*written = need;
	return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS axn_query_assoc_info(struct axn_adapter *ad, PVOID buf, ULONG len,
					PULONG written, PULONG needed)
{
	PNDIS_802_11_ASSOCIATION_INFORMATION ai = buf;
	struct axw_link link;
	axw_u32 req_len = 0, resp_len = 0;
	axw_u16 capab, status, aid;
	ULONG hdr = sizeof(*ai), need;

	axw_get_assoc_ies(ad->ax, NULL, &req_len, NULL, &resp_len, &capab, &status, &aid);
	need = hdr + req_len + resp_len;
	if (len < need) {
		*needed = need;
		return NDIS_STATUS_INVALID_LENGTH;
	}
	axw_get_link(ad->ax, &link);
	RtlZeroMemory(ai, hdr);
	ai->Length = hdr;
	ai->AvailableRequestFixedIEs = NDIS_802_11_AI_REQFI_CAPABILITIES |
				       NDIS_802_11_AI_REQFI_LISTENINTERVAL;
	ai->RequestFixedIEs.Capabilities = link.capability & 0x0031;	/* ESS, privacy, short preamble */
	ai->RequestFixedIEs.ListenInterval = 5;
	ai->AvailableResponseFixedIEs = NDIS_802_11_AI_RESFI_CAPABILITIES |
					NDIS_802_11_AI_RESFI_STATUSCODE |
					NDIS_802_11_AI_RESFI_ASSOCIATIONID;
	ai->ResponseFixedIEs.Capabilities = capab;
	ai->ResponseFixedIEs.StatusCode = status;
	ai->ResponseFixedIEs.AssociationId = aid;
	ai->RequestIELength = req_len;
	ai->OffsetRequestIEs = hdr;
	ai->ResponseIELength = resp_len;
	ai->OffsetResponseIEs = hdr + req_len;
	axw_get_assoc_ies(ad->ax, (UCHAR *)buf + hdr, &req_len, (UCHAR *)buf + hdr + ai->RequestIELength,
			  &resp_len, &capab, &status, &aid);
	*written = need;
	return NDIS_STATUS_SUCCESS;
}

static const NDIS_802_11_AUTHENTICATION_ENCRYPTION axn_auth_enc[] = {
	{ Ndis802_11AuthModeOpen,	Ndis802_11EncryptionDisabled },
	{ Ndis802_11AuthModeOpen,	Ndis802_11Encryption1Enabled },
	{ Ndis802_11AuthModeShared,	Ndis802_11EncryptionDisabled },
	{ Ndis802_11AuthModeShared,	Ndis802_11Encryption1Enabled },
	{ Ndis802_11AuthModeWPA,	Ndis802_11Encryption2Enabled },
	{ Ndis802_11AuthModeWPA,	Ndis802_11Encryption3Enabled },
	{ Ndis802_11AuthModeWPAPSK,	Ndis802_11Encryption2Enabled },
	{ Ndis802_11AuthModeWPAPSK,	Ndis802_11Encryption3Enabled },
	{ Ndis802_11AuthModeWPA2,	Ndis802_11Encryption2Enabled },
	{ Ndis802_11AuthModeWPA2,	Ndis802_11Encryption3Enabled },
	{ Ndis802_11AuthModeWPA2PSK,	Ndis802_11Encryption2Enabled },
	{ Ndis802_11AuthModeWPA2PSK,	Ndis802_11Encryption3Enabled },
};

static NDIS_STATUS NTAPI axn_query(NDIS_HANDLE ctx, NDIS_OID oid, PVOID buf, ULONG len,
				   PULONG written, PULONG needed)
{
	struct axn_adapter *ad = ctx;
	struct axw_stats stats;
	struct axw_link link;
	union {
		ULONG u32;
		ULONG64 u64;
		USHORT u16;
		LONG s32;
		UCHAR mac[6];
		NDIS_802_11_SSID ssid;
		NDIS_802_11_CONFIGURATION cfg;
		NDIS_802_11_RATES rates;
		struct {
			ULONG n;
			NDIS_802_11_NETWORK_TYPE t[3];
		} types;
		NDIS_802_11_PMKID pmkid;
		NDIS_PNP_CAPABILITIES pnp;
	} v;
	const void *src = &v;
	ULONG n = sizeof(ULONG);
	UCHAR perm[6];
	NDIS_STATUS st = NDIS_STATUS_SUCCESS;

	*written = 0;
	*needed = 0;
	RtlZeroMemory(&v, sizeof(v));
	switch (oid) {
	case OID_GEN_SUPPORTED_LIST:
		src = axn_oids;
		n = sizeof(axn_oids);
		break;
	case OID_GEN_HARDWARE_STATUS:
		v.u32 = NdisHardwareStatusReady;
		break;
	case OID_GEN_MEDIA_SUPPORTED:
	case OID_GEN_MEDIA_IN_USE:
		v.u32 = NdisMedium802_3;
		break;
	case OID_GEN_PHYSICAL_MEDIUM:
		v.u32 = NdisPhysicalMediumWirelessLan;
		break;
	case OID_GEN_MAXIMUM_LOOKAHEAD:
	case OID_GEN_MAXIMUM_FRAME_SIZE:
		v.u32 = AXN_MAX_FRAME - 14;
		break;
	case OID_GEN_CURRENT_LOOKAHEAD:
		v.u32 = ad->lookahead;
		break;
	case OID_GEN_MAXIMUM_TOTAL_SIZE:
	case OID_GEN_TRANSMIT_BLOCK_SIZE:
	case OID_GEN_RECEIVE_BLOCK_SIZE:
		v.u32 = AXN_MAX_FRAME;
		break;
	case OID_GEN_TRANSMIT_BUFFER_SPACE:
	case OID_GEN_RECEIVE_BUFFER_SPACE:
		v.u32 = AXN_MAX_FRAME * 64;
		break;
	case OID_GEN_LINK_SPEED:	/* in 100 b/s */
		axw_get_link(ad->ax, &link);
		v.u32 = link.connected && link.tx_rate_100kbps ? link.tx_rate_100kbps * 1000 : 540000;
		break;
	case OID_GEN_VENDOR_ID:
		axw_get_mac(ad->ax, v.mac, perm);
		v.u32 = perm[0] | (perm[1] << 8) | (perm[2] << 16);
		break;
	case OID_GEN_VENDOR_DESCRIPTION:
		src = axn_vendor_desc;
		n = sizeof(axn_vendor_desc);
		break;
	case OID_GEN_VENDOR_DRIVER_VERSION:
		v.u32 = 0x00000400;
		break;
	case OID_GEN_DRIVER_VERSION:
		v.u16 = (5 << 8) | 1;
		n = sizeof(USHORT);
		break;
	case OID_GEN_CURRENT_PACKET_FILTER:
		v.u32 = ad->packet_filter;
		break;
	case OID_GEN_MAC_OPTIONS:
		v.u32 = NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA | NDIS_MAC_OPTION_TRANSFERS_NOT_PEND |
			NDIS_MAC_OPTION_NO_LOOPBACK;
		break;
	case OID_GEN_MEDIA_CONNECT_STATUS:
		v.u32 = ad->connected ? NdisMediaStateConnected : NdisMediaStateDisconnected;
		break;
	case OID_GEN_MAXIMUM_SEND_PACKETS:
		v.u32 = 32;
		break;
	case OID_GEN_XMIT_OK:
	case OID_GEN_RCV_OK:
	case OID_GEN_XMIT_ERROR:
	case OID_GEN_RCV_ERROR:
	case OID_GEN_RCV_NO_BUFFER:
		axw_get_stats(ad->ax, &stats);
		v.u64 = oid == OID_GEN_XMIT_OK ? stats.tx_packets :
			oid == OID_GEN_RCV_OK ? stats.rx_packets :
			oid == OID_GEN_XMIT_ERROR ? stats.tx_errors + stats.tx_dropped :
			oid == OID_GEN_RCV_ERROR ? stats.rx_errors : stats.rx_dropped;
		n = len >= sizeof(ULONG64) ? sizeof(ULONG64) : sizeof(ULONG);
		break;
	case OID_802_3_PERMANENT_ADDRESS:
		axw_get_mac(ad->ax, perm, v.mac);
		n = 6;
		break;
	case OID_802_3_CURRENT_ADDRESS:
		axw_get_mac(ad->ax, v.mac, perm);
		n = 6;
		break;
	case OID_802_3_MULTICAST_LIST:
		src = ad->mcast;
		n = ad->mcast_count * 6;
		break;
	case OID_802_3_MAXIMUM_LIST_SIZE:
		v.u32 = AXN_MAX_MCAST;
		break;
	case OID_802_3_RCV_ERROR_ALIGNMENT:
	case OID_802_3_XMIT_ONE_COLLISION:
	case OID_802_3_XMIT_MORE_COLLISIONS:
		v.u32 = 0;
		break;
	/*
	 * Power management: answering this tells NDIS the adapter can be
	 * put in D3 and back instead of being halted around standby. No
	 * wake-up (Wake on LAN) support.
	 */
	case OID_PNP_CAPABILITIES:
		v.pnp.Flags = 0;
		v.pnp.WakeUpCapabilities.MinMagicPacketWakeUp = NdisDeviceStateUnspecified;
		v.pnp.WakeUpCapabilities.MinPatternWakeUp = NdisDeviceStateUnspecified;
		v.pnp.WakeUpCapabilities.MinLinkChangeWakeUp = NdisDeviceStateUnspecified;
		n = sizeof(v.pnp);
		break;
	case OID_PNP_QUERY_POWER:
		n = 0;
		break;

	case OID_802_11_BSSID:
		axw_get_link(ad->ax, &link);
		if (!link.connected)
			return NDIS_STATUS_ADAPTER_NOT_READY;
		RtlCopyMemory(v.mac, link.bssid, 6);
		n = 6;
		break;
	case OID_802_11_SSID:
		axw_get_link(ad->ax, &link);
		if (link.connected) {
			v.ssid.SsidLength = link.ssid_len;
			RtlCopyMemory(v.ssid.Ssid, link.ssid, link.ssid_len);
		} else {
			v.ssid = ad->desired_ssid;
		}
		n = sizeof(v.ssid);
		break;
	case OID_802_11_NETWORK_TYPES_SUPPORTED:
		v.types.n = 3;
		v.types.t[0] = Ndis802_11DS;
		v.types.t[1] = Ndis802_11OFDM24;
		v.types.t[2] = Ndis802_11OFDM5;
		n = sizeof(v.types);
		break;
	case OID_802_11_NETWORK_TYPE_IN_USE:
		axw_get_link(ad->ax, &link);
		v.u32 = axn_net_type(link.freq_mhz);
		break;
	case OID_802_11_RSSI:
		axw_get_link(ad->ax, &link);
		if (!link.connected)
			return NDIS_STATUS_ADAPTER_NOT_READY;
		v.s32 = link.signal_dbm;
		break;
	case OID_802_11_INFRASTRUCTURE_MODE:
		v.u32 = Ndis802_11Infrastructure;
		break;
	case OID_802_11_FRAGMENTATION_THRESHOLD:
	case OID_802_11_RTS_THRESHOLD:
		v.u32 = 2346;
		break;
	case OID_802_11_SUPPORTED_RATES:
	case OID_802_11_DESIRED_RATES:
		axw_get_link(ad->ax, &link);
		if (link.connected && link.rates[0]) {
			RtlCopyMemory(v.rates, link.rates, sizeof(v.rates));
		} else {
			static const UCHAR g[8] = { 0x82, 0x84, 0x8b, 0x96, 0x24, 0x30, 0x48, 0x6c };

			RtlCopyMemory(v.rates, g, sizeof(g));
		}
		n = sizeof(v.rates);
		break;
	case OID_802_11_CONFIGURATION:
		axw_get_link(ad->ax, &link);
		v.cfg.Length = sizeof(v.cfg);
		v.cfg.BeaconPeriod = link.beacon_interval ? link.beacon_interval : 100;
		v.cfg.DSConfig = link.freq_mhz * 1000;
		v.cfg.FHConfig.Length = sizeof(v.cfg.FHConfig);
		n = sizeof(v.cfg);
		break;
	case OID_802_11_POWER_MODE:
		v.u32 = Ndis802_11PowerModeCAM;
		break;
	case OID_802_11_TX_POWER_LEVEL:
		v.u32 = 100;	/* mW */
		break;
	case OID_802_11_BSSID_LIST:
		return axn_query_bssid_list(ad, buf, len, written, needed);
	case OID_802_11_AUTHENTICATION_MODE:
		v.u32 = ad->auth;
		break;
	case OID_802_11_ENCRYPTION_STATUS:
		v.u32 = ad->enc;
		if (!ad->keys) {
			if (ad->enc == Ndis802_11Encryption1Enabled)
				v.u32 = Ndis802_11Encryption1KeyAbsent;
			else if (ad->enc == Ndis802_11Encryption2Enabled)
				v.u32 = Ndis802_11Encryption2KeyAbsent;
			else if (ad->enc == Ndis802_11Encryption3Enabled)
				v.u32 = Ndis802_11Encryption3KeyAbsent;
		}
		break;
	case OID_802_11_PRIVACY_FILTER:
		v.u32 = ad->privacy_filter;
		break;
	case OID_802_11_ASSOCIATION_INFORMATION:
		return axn_query_assoc_info(ad, buf, len, written, needed);
	case OID_802_11_CAPABILITY: {
		ULONG need = FIELD_OFFSET(NDIS_802_11_CAPABILITY, AuthenticationEncryptionSupported) +
			     sizeof(axn_auth_enc);
		PNDIS_802_11_CAPABILITY c = buf;

		if (len < need) {
			*needed = need;
			return NDIS_STATUS_INVALID_LENGTH;
		}
		c->Length = need;
		c->Version = 2;
		c->NoOfPMKIDs = 3;
		c->NoOfAuthEncryptPairsSupported = sizeof(axn_auth_enc) / sizeof(axn_auth_enc[0]);
		RtlCopyMemory(c->AuthenticationEncryptionSupported, axn_auth_enc, sizeof(axn_auth_enc));
		*written = need;
		return NDIS_STATUS_SUCCESS;
	}
	case OID_802_11_PMKID:
		v.pmkid.Length = FIELD_OFFSET(NDIS_802_11_PMKID, BSSIDInfo);
		n = v.pmkid.Length;
		break;
	default:
		return NDIS_STATUS_NOT_SUPPORTED;
	}
	if (len < n) {
		*needed = n;
		return NDIS_STATUS_INVALID_LENGTH;
	}
	if (n)
		RtlCopyMemory(buf, src, n);
	*written = n;
	return st;
}

/* ------------------------------------------------------------------ */
/* set                                                                 */

static enum axw_enc axn_enc(NDIS_802_11_ENCRYPTION_STATUS e)
{
	switch (e) {
	case Ndis802_11Encryption1Enabled:
		return AXW_ENC_WEP;
	case Ndis802_11Encryption2Enabled:
		return AXW_ENC_TKIP;
	case Ndis802_11Encryption3Enabled:
		return AXW_ENC_AES;
	default:
		return AXW_ENC_NONE;
	}
}

static enum axw_auth axn_auth(NDIS_802_11_AUTHENTICATION_MODE m)
{
	switch (m) {
	case Ndis802_11AuthModeShared:		return AXW_AUTH_SHARED;
	case Ndis802_11AuthModeAutoSwitch:	return AXW_AUTH_AUTO;
	case Ndis802_11AuthModeWPA:		return AXW_AUTH_WPA;
	case Ndis802_11AuthModeWPAPSK:		return AXW_AUTH_WPA_PSK;
	case Ndis802_11AuthModeWPANone:		return AXW_AUTH_WPA_NONE;
	case Ndis802_11AuthModeWPA2:		return AXW_AUTH_WPA2;
	case Ndis802_11AuthModeWPA2PSK:		return AXW_AUTH_WPA2_PSK;
	default:				return AXW_AUTH_OPEN;
	}
}

static NDIS_STATUS axn_errno(int err)
{
	switch (err) {
	case 0:		return NDIS_STATUS_SUCCESS;
	case -12:	return NDIS_STATUS_RESOURCES;		/* ENOMEM */
	case -22:	return NDIS_STATUS_INVALID_DATA;	/* EINVAL */
	case -95:	return NDIS_STATUS_NOT_SUPPORTED;	/* EOPNOTSUPP */
	case -100:	return NDIS_STATUS_ADAPTER_NOT_READY;	/* ENETDOWN */
	default:	return NDIS_STATUS_FAILURE;
	}
}

static void axn_do_connect(struct axn_adapter *ad)
{
	struct axw_connect c;
	int ret;

	if (!ad->desired_ssid.SsidLength || ad->desired_ssid.SsidLength > 32)
		return;
	c.ssid = ad->desired_ssid.Ssid;
	c.ssid_len = ad->desired_ssid.SsidLength;
	c.bssid = ad->have_bssid ? ad->desired_bssid : NULL;
	c.auth = axn_auth(ad->auth);
	c.enc = axn_enc(ad->enc);
	ret = axw_connect(ad->ax, &c);
	if (ret)
		AXN_LOG("connect: %d\n", ret);
}

/* runs the pending set request at PASSIVE_LEVEL */
static VOID NTAPI axn_set_worker(PNDIS_WORK_ITEM item, PVOID ctx)
{
	struct axn_adapter *ad = ctx;
	NDIS_STATUS st = NDIS_STATUS_SUCCESS;
	PVOID buf = ad->req_buf;
	int ret = 0;

	(void)item;
	switch (ad->req_oid) {
	case OID_802_11_BSSID_LIST_SCAN:
		ret = axw_scan(ad->ax, NULL, 0);
		/* WZC treats a failed scan as fatal; results simply stay as they are */
		ret = 0;
		break;
	case OID_802_11_SSID: {
		PNDIS_802_11_SSID s = buf;

		ad->desired_ssid = *s;
		ad->have_bssid = FALSE;
		ad->keys = 0;
		axn_do_connect(ad);
		break;
	}
	case OID_802_11_BSSID:
		RtlCopyMemory(ad->desired_bssid, buf, 6);
		ad->have_bssid = TRUE;
		axn_do_connect(ad);
		break;
	case OID_PNP_SET_POWER: {
		NDIS_DEVICE_POWER_STATE ps = *(NDIS_DEVICE_POWER_STATE *)buf;

		if (ps == NdisDeviceStateD0) {
			if (ad->powered_down) {
				ret = lkpi_pci_power_up(ad->pdev);
				AXN_LOG("power on (D0): card %d\n", ret);
				ad->powered_down = FALSE;
				ret = 0;	/* not fatal: the adapter stays, without a card */
			}
		} else if (!ad->powered_down) {
			AXN_LOG("power off (D%d)\n", (int)ps - 1);
			axw_suspend(ad->ax);
			lkpi_pci_power_down(ad->pdev);
			ad->powered_down = TRUE;
		}
		break;
	}
	case OID_802_11_DISASSOCIATE:
		ret = axw_disconnect(ad->ax);
		ad->desired_ssid.SsidLength = 0;
		ad->keys = 0;
		break;
	case OID_802_11_ADD_WEP: {
		PNDIS_802_11_WEP w = buf;
		struct axw_key k;

		RtlZeroMemory(&k, sizeof(k));
		k.index = w->KeyIndex & 0x3;
		k.tx = (w->KeyIndex & 0x80000000) != 0;
		k.key = w->KeyMaterial;
		k.key_len = w->KeyLength;
		k.enc = axn_enc(ad->enc);
		ret = axw_add_key(ad->ax, &k);
		if (!ret)
			ad->keys++;
		break;
	}
	case OID_802_11_REMOVE_WEP:
		ret = axw_remove_key(ad->ax, *(PULONG)buf & 0x3, 0, NULL);
		break;
	case OID_802_11_ADD_KEY: {
		PNDIS_802_11_KEY nk = buf;
		struct axw_key k;

		RtlZeroMemory(&k, sizeof(k));
		k.index = nk->KeyIndex & 0xff;
		k.tx = (nk->KeyIndex & 0x80000000) != 0;
		k.pairwise = (nk->KeyIndex & 0x40000000) != 0;
		k.rsc_valid = (nk->KeyIndex & 0x20000000) != 0;
		k.rsc = nk->KeyRSC;
		k.bssid = nk->BSSID;
		k.key = nk->KeyMaterial;
		k.key_len = nk->KeyLength;
		k.enc = axn_enc(ad->enc);
		ret = axw_add_key(ad->ax, &k);
		if (!ret)
			ad->keys++;
		break;
	}
	case OID_802_11_REMOVE_KEY: {
		PNDIS_802_11_REMOVE_KEY rk = buf;

		ret = axw_remove_key(ad->ax, rk->KeyIndex & 0xff, (rk->KeyIndex & 0x40000000) != 0,
				     rk->BSSID);
		break;
	}
	case OID_802_11_RELOAD_DEFAULTS:
		axw_clear_keys(ad->ax);
		ad->keys = 0;
		break;
	default:
		st = NDIS_STATUS_NOT_SUPPORTED;
		break;
	}
	if (st == NDIS_STATUS_SUCCESS)
		st = axn_errno(ret);
	NdisMSetInformationComplete(ad->handle, st);
}

static NDIS_STATUS NTAPI axn_set(NDIS_HANDLE ctx, NDIS_OID oid, PVOID buf, ULONG len,
				 PULONG read, PULONG needed)
{
	struct axn_adapter *ad = ctx;
	ULONG need = 0, v;

	*read = 0;
	*needed = 0;
	switch (oid) {
	case OID_GEN_CURRENT_PACKET_FILTER:
		if (len < 4) { need = 4; break; }
		ad->packet_filter = *(PULONG)buf;
		*read = 4;
		return NDIS_STATUS_SUCCESS;
	case OID_GEN_CURRENT_LOOKAHEAD:
		if (len < 4) { need = 4; break; }
		ad->lookahead = *(PULONG)buf;
		*read = 4;
		return NDIS_STATUS_SUCCESS;
	case OID_802_3_MULTICAST_LIST:
		if (len % 6)
			return NDIS_STATUS_INVALID_LENGTH;
		if (len / 6 > AXN_MAX_MCAST)
			return NDIS_STATUS_MULTICAST_FULL;
		RtlCopyMemory(ad->mcast, buf, len);	/* all multicast is received anyway */
		ad->mcast_count = len / 6;
		*read = len;
		return NDIS_STATUS_SUCCESS;
	case OID_PNP_SET_POWER:		/* in the worker: unbinds/rebinds the card */
		if (len < sizeof(NDIS_DEVICE_POWER_STATE)) { need = sizeof(NDIS_DEVICE_POWER_STATE); break; }
		break;

	case OID_802_11_INFRASTRUCTURE_MODE:
		if (len < 4) { need = 4; break; }
		v = *(PULONG)buf;
		*read = 4;
		return v == Ndis802_11IBSS ? NDIS_STATUS_NOT_SUPPORTED : NDIS_STATUS_SUCCESS;
	case OID_802_11_AUTHENTICATION_MODE:
		if (len < 4) { need = 4; break; }
		v = *(PULONG)buf;
		if (v >= Ndis802_11AuthModeMax || v == Ndis802_11AuthModeWPANone)
			return NDIS_STATUS_NOT_SUPPORTED;
		ad->auth = v;
		*read = 4;
		return NDIS_STATUS_SUCCESS;
	case OID_802_11_ENCRYPTION_STATUS:
		if (len < 4) { need = 4; break; }
		v = *(PULONG)buf;
		if (v != Ndis802_11EncryptionDisabled && v != Ndis802_11Encryption1Enabled &&
		    v != Ndis802_11Encryption2Enabled && v != Ndis802_11Encryption3Enabled)
			return NDIS_STATUS_NOT_SUPPORTED;
		ad->enc = v;
		*read = 4;
		return NDIS_STATUS_SUCCESS;
	case OID_802_11_PRIVACY_FILTER:
		if (len < 4) { need = 4; break; }
		ad->privacy_filter = *(PULONG)buf;
		*read = 4;
		return NDIS_STATUS_SUCCESS;
	case OID_802_11_POWER_MODE:
	case OID_802_11_FRAGMENTATION_THRESHOLD:
	case OID_802_11_RTS_THRESHOLD:
	case OID_802_11_NETWORK_TYPE_IN_USE:
	case OID_802_11_TX_POWER_LEVEL:
	case OID_802_11_CONFIGURATION:
	case OID_802_11_DESIRED_RATES:
	case OID_802_11_PMKID:
		*read = len;	/* accepted, not used */
		return NDIS_STATUS_SUCCESS;

	/* the ones that talk to the stack: run at PASSIVE_LEVEL */
	case OID_802_11_BSSID_LIST_SCAN:
	case OID_802_11_DISASSOCIATE:
	case OID_802_11_RELOAD_DEFAULTS:
		break;
	case OID_802_11_SSID:
		if (len < sizeof(NDIS_802_11_SSID)) { need = sizeof(NDIS_802_11_SSID); break; }
		if (((PNDIS_802_11_SSID)buf)->SsidLength > 32)
			return NDIS_STATUS_INVALID_DATA;
		break;
	case OID_802_11_BSSID:
		if (len < 6) { need = 6; break; }
		break;
	case OID_802_11_ADD_WEP:
		if (len < FIELD_OFFSET(NDIS_802_11_WEP, KeyMaterial) ||
		    len < FIELD_OFFSET(NDIS_802_11_WEP, KeyMaterial) + ((PNDIS_802_11_WEP)buf)->KeyLength ||
		    ((PNDIS_802_11_WEP)buf)->KeyLength > 16)
			return NDIS_STATUS_INVALID_LENGTH;
		break;
	case OID_802_11_REMOVE_WEP:
		if (len < 4) { need = 4; break; }
		break;
	case OID_802_11_ADD_KEY:
		if (len < FIELD_OFFSET(NDIS_802_11_KEY, KeyMaterial) ||
		    len < FIELD_OFFSET(NDIS_802_11_KEY, KeyMaterial) + ((PNDIS_802_11_KEY)buf)->KeyLength ||
		    ((PNDIS_802_11_KEY)buf)->KeyLength > 32)
			return NDIS_STATUS_INVALID_LENGTH;
		break;
	case OID_802_11_REMOVE_KEY:
		if (len < sizeof(NDIS_802_11_REMOVE_KEY)) { need = sizeof(NDIS_802_11_REMOVE_KEY); break; }
		break;
	default:
		return NDIS_STATUS_NOT_SUPPORTED;
	}
	if (need) {
		*needed = need;
		return NDIS_STATUS_INVALID_LENGTH;
	}
	if (len > sizeof(ad->req_buf))
		return NDIS_STATUS_INVALID_LENGTH;
	ad->req_oid = oid;
	ad->req_len = len;
	if (len)
		RtlCopyMemory(ad->req_buf, buf, len);
	*read = len;
	/* NDIS calls work items stdcall (the DDK builds with /Gz); mingw's
	 * NDIS_PROC typedef lacks the attribute */
	NdisInitializeWorkItem(&ad->work, (NDIS_PROC)(void *)axn_set_worker, ad);
	NdisScheduleWorkItem(&ad->work);
	return NDIS_STATUS_PENDING;
}

/* ------------------------------------------------------------------ */
/* data                                                                */

static VOID NTAPI axn_send_packets(NDIS_HANDLE ctx, PPNDIS_PACKET pkts, UINT count)
{
	struct axn_adapter *ad = ctx;
	UINT i;

	for (i = 0; i < count; i++) {
		PNDIS_PACKET pkt = pkts[i];
		PNDIS_BUFFER buf;
		UINT total = 0, nbufs = 0;
		NDIS_STATUS st = NDIS_STATUS_FAILURE;
		void *skb, *data;
		UCHAR *p;

		NdisQueryPacket(pkt, NULL, &nbufs, &buf, &total);
		if (total >= 14 && total <= AXN_MAX_FRAME && ad->connected &&
		    (skb = axw_tx_alloc(ad->ax, total, &data))) {
			p = data;
			st = NDIS_STATUS_SUCCESS;
			while (buf) {
				PVOID va;
				UINT blen;

				NdisQueryBufferSafe(buf, &va, &blen, NormalPagePriority);
				if (!va) {
					st = NDIS_STATUS_RESOURCES;
					break;
				}
				if (p + blen > (UCHAR *)data + total)
					blen = (UINT)((UCHAR *)data + total - p);
				RtlCopyMemory(p, va, blen);
				p += blen;
				NdisGetNextBuffer(buf, &buf);
			}
			if (st == NDIS_STATUS_SUCCESS)
				axw_tx_send(ad->ax, skb);
			else
				axw_tx_free(skb);
		}
		NdisMSendComplete(ad->handle, pkt, st);
	}
}

static VOID NTAPI axn_return_packet(NDIS_HANDLE ctx, PNDIS_PACKET pkt)
{
	/* never called: every receive is indicated with NDIS_STATUS_RESOURCES */
	(void)ctx;
	(void)pkt;
}

/* ------------------------------------------------------------------ */
/* lifetime                                                            */

static void axn_free(struct axn_adapter *ad)
{
	if (ad->buf_pool)
		NdisFreeBufferPool(ad->buf_pool);
	if (ad->pkt_pool)
		NdisFreePacketPool(ad->pkt_pool);
	NdisFreeMemory(ad, sizeof(*ad), 0);
}

/* an Advanced-tab property (REG_SZ number), or @def if absent */
static ULONG axn_read_param(NDIS_HANDLE cfg, PWSTR name, ULONG def)
{
	PNDIS_CONFIGURATION_PARAMETER p;
	NDIS_STATUS st;
	NDIS_STRING s;

	NdisInitUnicodeString(&s, name);
	NdisReadConfiguration(&st, &p, cfg, &s, NdisParameterInteger);
	if (st != NDIS_STATUS_SUCCESS || p->ParameterType != NdisParameterInteger)
		return def;
	return p->ParameterData.IntegerData;
}

static void axn_read_config(struct axn_adapter *ad, NDIS_HANDLE wrapper_ctx)
{
	struct axw_config cfg;
	ULONG agg = 0, bt_coex = 1;
	NDIS_HANDLE ch;
	NDIS_STATUS st;

	RtlZeroMemory(&cfg, sizeof(cfg));
	NdisOpenConfiguration(&st, &ch, wrapper_ctx);
	if (st == NDIS_STATUS_SUCCESS) {
		PVOID na;
		UINT na_len;

		cfg.max_width_2g = axn_read_param(ch, L"ChannelWidth24", 0);
		cfg.max_width_5g = axn_read_param(ch, L"ChannelWidth5", 0);
		cfg.bands = axn_read_param(ch, L"WirelessBands", 0);
		cfg.pref_band = axn_read_param(ch, L"PreferredBand", 0);
		cfg.phy_mode = axn_read_param(ch, L"WirelessMode", 0);
		cfg.txpower_dbm = axn_read_param(ch, L"TransmitPower", 0);
		cfg.power_save = axn_read_param(ch, L"PowerSaving", 0);
		agg = axn_read_param(ch, L"Aggregation", 0);
		{
			/* Roaming Aggressiveness: 0 off .. 5 highest; scan below
			 * trigger, move for an AP this many dB better */
			static const struct { LONG trigger; ULONG delta; } ra[] = {
				{ 0, 0 }, { -80, 15 }, { -75, 12 }, { -70, 10 }, { -65, 8 }, { -60, 6 },
			};
			ULONG r = axn_read_param(ch, L"RoamingAggressiveness", 3);

			if (r >= ARRAYSIZE(ra))
				r = 3;
			cfg.roam_trigger_dbm = ra[r].trigger;
			cfg.roam_delta_db = ra[r].delta;
		}
		bt_coex = axn_read_param(ch, L"BtCoexistence", 1);
		ad->no_link_pm = axn_read_param(ch, L"PciePowerSaving", 1) == 0;
		/* standard "NetworkAddress" (12 hex digits) */
		NdisReadNetworkAddress(&st, &na, &na_len, ch);
		if (st == NDIS_STATUS_SUCCESS && na_len == 6) {
			RtlCopyMemory(cfg.mac, na, 6);
			cfg.have_mac = 1;
		}
		NdisCloseConfiguration(ch);
	}
	axw_set_config(ad->ax, &cfg);
	axw_iwl_params(agg, bt_coex);
}

static NDIS_STATUS NTAPI axn_initialize(PNDIS_STATUS open_err, PUINT medium_index,
					PNDIS_MEDIUM media, UINT media_count,
					NDIS_HANDLE handle, NDIS_HANDLE wrapper_ctx)
{
	struct axn_adapter *ad;
	struct lkpi_os_pci_glue glue;
	PNDIS_RESOURCE_LIST res;
	UCHAR res_buf[512];
	UINT res_len = sizeof(res_buf), i;
	ULONG bus = 0, addr = 0, len;
	NDIS_STATUS st;
	int ret;

	(void)open_err;
	for (i = 0; i < media_count; i++)
		if (media[i] == NdisMedium802_3)
			break;
	if (i == media_count)
		return NDIS_STATUS_UNSUPPORTED_MEDIA;
	*medium_index = i;

	st = NdisAllocateMemoryWithTag((PVOID *)&ad, sizeof(*ad), AXN_TAG);
	if (st != NDIS_STATUS_SUCCESS)
		return st;
	NdisZeroMemory(ad, sizeof(*ad));
	ad->handle = handle;
	ad->packet_filter = 0;
	ad->lookahead = AXN_MAX_FRAME - 14;
	ad->auth = Ndis802_11AuthModeOpen;
	ad->enc = Ndis802_11EncryptionDisabled;
	ad->privacy_filter = Ndis802_11PrivFilterAcceptAll;

	NdisMSetAttributesEx(handle, ad, 0,
			     NDIS_ATTRIBUTE_DESERIALIZE | NDIS_ATTRIBUTE_BUS_MASTER |
			     NDIS_ATTRIBUTE_SURPRISE_REMOVE_OK |
			     /* a set that talks to the stack may take a while; no
			      * reset (and request abort) behind our back */
			     NDIS_ATTRIBUTE_IGNORE_REQUEST_TIMEOUT |
			     NDIS_ATTRIBUTE_IGNORE_PACKET_TIMEOUT, NdisInterfacePci);
	NdisMGetDeviceProperty(handle, &ad->pdo, &ad->fdo, &ad->next, NULL, NULL);

	/*
	 * The completion macros call through NDIS_MINIPORT_BLOCK at offsets
	 * from mingw's header (checked at build time for x86 only). The
	 * context just set must read back from it, and the handlers must be
	 * NDIS's; otherwise stop here rather than jump through a wrong field.
	 */
	{
		PNDIS_MINIPORT_BLOCK b = (PNDIS_MINIPORT_BLOCK)handle;
		ULONG_PTR ndis = (ULONG_PTR)(void *)NdisMSetAttributesEx, lo = ndis - 0x400000, hi = ndis + 0x400000;
		void *h[] = { (void *)b->SendCompleteHandler, (void *)b->StatusHandler,
			      (void *)b->StatusCompleteHandler, (void *)b->QueryCompleteHandler,
			      (void *)b->SetCompleteHandler, (void *)b->PacketIndicateHandler };
		int i, bad = b->MiniportAdapterContext != (NDIS_HANDLE)ad;

		for (i = 0; i < ARRAYSIZE(h); i++)
			if (h[i] && ((ULONG_PTR)h[i] < lo || (ULONG_PTR)h[i] > hi))
				bad = 1;
		AXN_LOG("miniport block: context %s, handlers %p %p %p %p %p %p%s\n",
			b->MiniportAdapterContext == (NDIS_HANDLE)ad ? "ok" : "WRONG",
			h[0], h[1], h[2], h[3], h[4], h[5], bad ? " - layout does not match this Windows" : "");
		if (bad) {
			axn_free(ad);
			return NDIS_STATUS_FAILURE;
		}
	}

	NdisAllocatePacketPool(&st, &ad->pkt_pool, AXN_RX_POOL, PROTOCOL_RESERVED_SIZE_IN_PACKET);
	if (st == NDIS_STATUS_SUCCESS)
		NdisAllocateBufferPool(&st, &ad->buf_pool, AXN_RX_POOL);
	if (st != NDIS_STATUS_SUCCESS) {
		axn_free(ad);
		return NDIS_STATUS_RESOURCES;
	}

	/* resources (translated) */
	res = (PNDIS_RESOURCE_LIST)res_buf;
	NdisMQueryAdapterResources(&st, wrapper_ctx, res, &res_len);
	if (st != NDIS_STATUS_SUCCESS) {
		AXN_LOG("no adapter resources (0x%08lx)\n", st);
		axn_free(ad);
		return NDIS_STATUS_RESOURCE_CONFLICT;
	}
	RtlZeroMemory(&glue, sizeof(glue));
	for (i = 0; i < res->Count; i++) {
		PCM_PARTIAL_RESOURCE_DESCRIPTOR d = &res->PartialDescriptors[i];

		switch (d->Type) {
		case CmResourceTypeMemory: {
			int bar = axn_bar_index(ad, (ULONGLONG)d->u.Memory.Start.QuadPart);

			if (bar < 0) {
				AXN_LOG("memory %08lx matches no BAR\n", d->u.Memory.Start.LowPart);
				break;
			}
			glue.bar[bar].phys = (lkpi_os_u64)d->u.Memory.Start.QuadPart;
			glue.bar[bar].len = d->u.Memory.Length;
			glue.bar[bar].is_mem = 1;
			break;
		}
		case CmResourceTypeInterrupt:
			ad->int_vector = d->u.Interrupt.Vector;
			ad->int_level = d->u.Interrupt.Level;
			ad->int_mode = (d->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ?
				       NdisInterruptLatched : NdisInterruptLevelSensitive;
			/* PCI INTx lines are shareable whatever the descriptor says */
			ad->int_shared = TRUE;
			ad->have_int = TRUE;
			glue.irq_vector = d->u.Interrupt.Level ? d->u.Interrupt.Level : 1;
			break;
		default:
			break;
		}
	}

	if (ad->pdo) {
		IoGetDeviceProperty(ad->pdo, DevicePropertyBusNumber, sizeof(bus), &bus, &len);
		if (NT_SUCCESS(IoGetDeviceProperty(ad->pdo, DevicePropertyAddress, sizeof(addr), &addr, &len)))
			addr = ((addr >> 16) << 3) | (addr & 0xffff);
	}
	glue.ctx = ad;
	glue.bus = bus;
	glue.devfn = addr;
	glue.irq_msi_capable = 0;
	glue.cfg_read = axn_cfg_read;
	glue.cfg_write = axn_cfg_write;
	glue.irq_connect = axn_irq_connect;
	glue.irq_disconnect = axn_irq_disconnect;
	glue.irq_sync = axn_irq_sync;
	glue.os_device = ad->fdo;

	ad->ax = axw_create(ad, &axn_host_ops);
	if (!ad->ax) {
		axn_free(ad);
		return NDIS_STATUS_RESOURCES;
	}
	axn_read_config(ad, wrapper_ctx);	/* Advanced tab */
	glue.no_link_pm = ad->no_link_pm;
	ad->pdev = lkpi_pci_attach(&glue);
	if (!ad->pdev) {
		AXN_LOG("no driver for this card\n");
		axw_destroy(ad->ax);
		axn_free(ad);
		return NDIS_STATUS_ADAPTER_NOT_FOUND;
	}
	ret = axw_bind(ad->ax, ad->pdev, AXN_BIND_TIMEOUT_MS);
	if (ret) {
		AXN_LOG("wireless interface did not come up: %d\n", ret);
		axw_unbind(ad->ax);
		lkpi_pci_detach(ad->pdev);
		axw_destroy(ad->ax);
		axn_irq_disconnect(ad);
		axn_free(ad);
		return NDIS_STATUS_FAILURE;
	}
	/* start disconnected until WZC (or the user) picks a network */
	NdisMIndicateStatus(handle, NDIS_STATUS_MEDIA_DISCONNECT, NULL, 0);
	NdisMIndicateStatusComplete(handle);
	AXN_LOG("adapter ready\n");
	return NDIS_STATUS_SUCCESS;
}

static VOID NTAPI axn_halt(NDIS_HANDLE ctx)
{
	struct axn_adapter *ad = ctx;

	AXN_LOG("halt\n");
	axw_unbind(ad->ax);
	lkpi_pci_detach(ad->pdev);
	axw_destroy(ad->ax);
	axn_irq_disconnect(ad);
	axn_free(ad);
}

static NDIS_STATUS NTAPI axn_reset(PBOOLEAN addressing_reset, NDIS_HANDLE ctx)
{
	(void)ctx;
	*addressing_reset = FALSE;
	return NDIS_STATUS_SUCCESS;
}

static BOOLEAN NTAPI axn_check_for_hang(NDIS_HANDLE ctx)
{
	(void)ctx;
	return FALSE;
}

static VOID NTAPI axn_shutdown(PVOID ctx)
{
	/* system shutdown at high IRQL: nothing safe to do; the card is reset at boot */
	(void)ctx;
}

static VOID NTAPI axn_pnp_event(NDIS_HANDLE ctx, NDIS_DEVICE_PNP_EVENT ev, PVOID buf, ULONG len)
{
	(void)ctx; (void)buf; (void)len;
	if (ev == NdisDevicePnPEventSurpriseRemoved)
		AXN_LOG("surprise removal\n");
}

/* ------------------------------------------------------------------ */
/* driver                                                              */

static NDIS_HANDLE axn_wrapper;
static int axn_lkpi_ok;

static VOID NTAPI axn_unload(PDRIVER_OBJECT drv)
{
	(void)drv;
	if (axn_lkpi_ok)
		lkpi_exit();
	axn_lkpi_ok = 0;
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING reg)
{
	NDIS51_MINIPORT_CHARACTERISTICS ch;
	NDIS_STATUS st;
	int ret;

	NdisMInitializeWrapper(&axn_wrapper, drv, reg, NULL);
	if (!axn_wrapper)
		return STATUS_UNSUCCESSFUL;

	ret = lkpi_init();
	if (ret) {
		AXN_LOG("lkpi_init failed: %d\n", ret);
		NdisTerminateWrapper(axn_wrapper, NULL);
		return STATUS_UNSUCCESSFUL;
	}
	axn_lkpi_ok = 1;

	NdisZeroMemory(&ch, sizeof(ch));
	ch.MajorNdisVersion = 5;
	ch.MinorNdisVersion = 1;
	ch.InitializeHandler = axn_initialize;
	ch.HaltHandler = axn_halt;
	ch.ISRHandler = axn_ndis_isr;
	ch.HandleInterruptHandler = axn_handle_interrupt;
	ch.ResetHandler = axn_reset;
	ch.CheckForHangHandler = axn_check_for_hang;
	ch.QueryInformationHandler = axn_query;
	ch.SetInformationHandler = axn_set;
	ch.SendPacketsHandler = axn_send_packets;
	ch.ReturnPacketHandler = axn_return_packet;
	ch.AdapterShutdownHandler = axn_shutdown;
	ch.PnPEventNotifyHandler = axn_pnp_event;

	st = NdisMRegisterMiniport(axn_wrapper, (PNDIS_MINIPORT_CHARACTERISTICS)&ch, sizeof(ch));
	if (st != NDIS_STATUS_SUCCESS) {
		AXN_LOG("NdisMRegisterMiniport failed 0x%08lx\n", st);
		lkpi_exit();
		axn_lkpi_ok = 0;
		NdisTerminateWrapper(axn_wrapper, NULL);
		return STATUS_UNSUCCESSFUL;
	}
	NdisMRegisterUnloadHandler(axn_wrapper, axn_unload);
	return STATUS_SUCCESS;
}
