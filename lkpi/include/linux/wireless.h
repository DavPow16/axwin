/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_WIRELESS_H
#define LKPI_LINUX_WIRELESS_H

#include <linux/types.h>
#define IW_MAX_BITRATES 32
/* Wireless extensions are not built; these only satisfy prototypes. */
struct iw_request_info;
struct iw_freq;
struct iw_point;
struct iw_param;
union iwreq_data;
struct net_device;
#define wireless_nlevent_flush(...) do { } while (0)

#endif
