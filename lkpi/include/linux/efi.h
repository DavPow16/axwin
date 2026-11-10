/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_EFI_H
#define LKPI_LINUX_EFI_H

#include <linux/types.h>
#include <linux/uuid.h>
typedef guid_t efi_guid_t;
typedef unsigned long efi_status_t;
#define EFI_GUID(a, b, c, d...) ((efi_guid_t){ GUID_INIT(a, b, c, d) })
#define EFI_RT_SUPPORTED_GET_VARIABLE 0x0001
#define efi_rt_services_supported(x) false

#endif
