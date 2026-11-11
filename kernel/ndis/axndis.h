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
 * These are macros that call through NDIS_MINIPORT_BLOCK; ndis.sys also
 * exports them as functions (for binary-compatible miniports). Use the
 * functions, so as not to depend on mingw's copy of the block layout.
 * NdisMIndicateReceivePacket has no export and stays a macro
 * (PacketIndicateHandler at offset 0xe8, as in the DDK).
 */
#undef NdisMIndicateStatus
#undef NdisMIndicateStatusComplete
#undef NdisMSendComplete
#undef NdisMSetInformationComplete
#undef NdisMQueryInformationComplete
NDISAPI VOID NTAPI NdisMIndicateStatus(NDIS_HANDLE MiniportAdapterHandle, NDIS_STATUS GeneralStatus,
				       PVOID StatusBuffer, UINT StatusBufferSize);
NDISAPI VOID NTAPI NdisMIndicateStatusComplete(NDIS_HANDLE MiniportAdapterHandle);
NDISAPI VOID NTAPI NdisMSendComplete(NDIS_HANDLE MiniportAdapterHandle, PNDIS_PACKET Packet,
				     NDIS_STATUS Status);
NDISAPI VOID NTAPI NdisMSetInformationComplete(NDIS_HANDLE MiniportAdapterHandle, NDIS_STATUS Status);
NDISAPI VOID NTAPI NdisMQueryInformationComplete(NDIS_HANDLE MiniportAdapterHandle, NDIS_STATUS Status);

#endif
