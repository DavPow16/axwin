/*
 * Build configuration for the Linux-side code (force-included).
 * Plays the role of include/generated/autoconf.h in a kernel build.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef LKPI_CONFIG_H
#define LKPI_CONFIG_H

#define __KERNEL__ 1
#define LKPI 1				/* "built with the axwin shim" */

/* architecture: 32-bit x86, little endian */
#define CONFIG_X86 1
#define CONFIG_X86_32 1
#define CONFIG_64BIT_DMA_ADDR 1		/* dma_addr_t is 64-bit (PAE-safe) */
#define CONFIG_ARCH_DMA_ADDR_T_64BIT 1
#define CONFIG_HZ 1000
#define CONFIG_PCI 1
#define CONFIG_NR_CPUS 32

/* wireless stack */
#define CONFIG_CFG80211 1
#define CONFIG_MAC80211 1
#define CONFIG_IWLWIFI 1
#define CONFIG_IWLMVM 1
#define CONFIG_IWLDVM 1
#define CONFIG_IWLWIFI_DEBUG 1	/* IWL_DEBUG_*; enabled per category via debug_level */		/* device tables only; dvm/ op mode not built */
/* not (yet) built: MLD (Wi-Fi 7), CSME (MEI), debugfs, tracing, LEDs,
 * ACPI/UEFI tables, KUnit. */

#include <linux/kconfig.h>

#endif
