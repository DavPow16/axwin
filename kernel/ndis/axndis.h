/*
 * <ndis.h> for an NDIS 5.1 miniport, with workarounds for mingw-w64's DDK
 * headers. Include this instead of <ndis.h>. Windows-side only.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef AXWIN_AXNDIS_H
#define AXWIN_AXNDIS_H

#define NDIS_MINIPORT_DRIVER 1
#define NDIS51_MINIPORT 1
#define NDIS51 1

#include <ntddk.h>

/*
 * ntddndis.h and ndis.h both define enum _NDIS_REQUEST_TYPE. Take the
 * first one under other names so the second (ndis.h's) is the real one.
 */
#define _NDIS_REQUEST_TYPE		_axw_ntddndis_request_type
#define NDIS_REQUEST_TYPE		axw_ntddndis_NDIS_REQUEST_TYPE
#define PNDIS_REQUEST_TYPE		axw_ntddndis_PNDIS_REQUEST_TYPE
#define NdisRequestQueryInformation	axw_NdisRequestQueryInformation
#define NdisRequestSetInformation	axw_NdisRequestSetInformation
#define NdisRequestQueryStatistics	axw_NdisRequestQueryStatistics
#define NdisRequestOpen			axw_NdisRequestOpen
#define NdisRequestClose		axw_NdisRequestClose
#define NdisRequestSend			axw_NdisRequestSend
#define NdisRequestTransferData		axw_NdisRequestTransferData
#define NdisRequestReset		axw_NdisRequestReset
#define NdisRequestGeneric1		axw_NdisRequestGeneric1
#define NdisRequestGeneric2		axw_NdisRequestGeneric2
#define NdisRequestGeneric3		axw_NdisRequestGeneric3
#define NdisRequestGeneric4		axw_NdisRequestGeneric4
typedef int NDIS_STATUS, *PNDIS_STATUS;
#include <ntddndis.h>
#undef _NDIS_REQUEST_TYPE
#undef NDIS_REQUEST_TYPE
#undef PNDIS_REQUEST_TYPE
#undef NdisRequestQueryInformation
#undef NdisRequestSetInformation
#undef NdisRequestQueryStatistics
#undef NdisRequestOpen
#undef NdisRequestClose
#undef NdisRequestSend
#undef NdisRequestTransferData
#undef NdisRequestReset
#undef NdisRequestGeneric1
#undef NdisRequestGeneric2
#undef NdisRequestGeneric3
#undef NdisRequestGeneric4

/* ndis.h's prototype of this WAN function is missing a comma */
#define NdisMWanIndicateReceiveComplete(...) axw_unused_NdisMWanIndicateReceiveComplete(void)

#include <ndis.h>

#undef NdisMWanIndicateReceiveComplete

/*
 * NdisMSendComplete, NdisMIndicateReceivePacket, NdisMIndicateStatus and
 * friends are macros calling through NDIS_MINIPORT_BLOCK, as in the DDK:
 * NDIS puts the handlers matching the miniport's kind there. (ndis.sys
 * also exports functions of those names, but they are the serialized-
 * miniport versions; NdisMSendComplete from a deserialized miniport
 * crashes in NDIS.) Check that mingw's block layout matches XP's, from
 * "dt ndis!_NDIS_MINIPORT_BLOCK" on XP/2003 x86. For x64 there is no
 * such reference here: axn_initialize checks the block at run time.
 */
#ifndef _WIN64
#define AXN_BLOCK_OFF(f, o) \
	_Static_assert(__builtin_offsetof(NDIS_MINIPORT_BLOCK, f) == (o), #f " offset")
AXN_BLOCK_OFF(MiniportAdapterContext, 0x00c);
AXN_BLOCK_OFF(PacketIndicateHandler, 0x0e8);
AXN_BLOCK_OFF(SendCompleteHandler, 0x0ec);
AXN_BLOCK_OFF(SendResourcesHandler, 0x0f0);
AXN_BLOCK_OFF(ResetCompleteHandler, 0x0f4);
AXN_BLOCK_OFF(SendPacketsHandler, 0x15c);
AXN_BLOCK_OFF(EthRxIndicateHandler, 0x164);
AXN_BLOCK_OFF(EthRxCompleteHandler, 0x170);
AXN_BLOCK_OFF(StatusHandler, 0x17c);
AXN_BLOCK_OFF(StatusCompleteHandler, 0x180);
AXN_BLOCK_OFF(TDCompleteHandler, 0x184);
AXN_BLOCK_OFF(QueryCompleteHandler, 0x188);
AXN_BLOCK_OFF(SetCompleteHandler, 0x18c);
#endif

#endif
