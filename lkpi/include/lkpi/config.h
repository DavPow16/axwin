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
#ifdef __x86_64__
#define CONFIG_X86_64 1
#define CONFIG_64BIT 1
#else
#define CONFIG_X86_32 1
#endif
#define CONFIG_64BIT_DMA_ADDR 1		/* dma_addr_t is 64-bit (PAE-safe) */
#define CONFIG_ARCH_DMA_ADDR_T_64BIT 1
#define CONFIG_HZ 1000
#define CONFIG_PCI 1
#define CONFIG_NET 1		/* netlink attribute building in lib/nlattr.c */
#define CONFIG_NR_CPUS 32

/* wireless stack */
#define CONFIG_CFG80211 1
#define CONFIG_MAC80211 1
#define CONFIG_IWLWIFI 1
#define CONFIG_IWLMVM 1
#define CONFIG_IWLDVM 1		/* device tables only; dvm/ op mode not built */
#define CONFIG_IWLWIFI_DEBUG 1	/* IWL_DEBUG_*; enabled per category via debug_level */
#define CONFIG_MAC80211_RC_MINSTREL 1	/* for drivers without their own (hwsim tests) */
#define CONFIG_MAC80211_RC_DEFAULT "minstrel_ht"	/* iwlwifi brings its own */
#define CONFIG_MAC80211_STA_HASH_MAX_SIZE 0

/* crypto library (generic C only) used by mac80211's software paths */
#define CONFIG_CRYPTO_LIB_AES 1
#define CONFIG_CRYPTO_LIB_AES_CBC_MACS 1
#define CONFIG_CRYPTO_LIB_AES_CTR 1
#define CONFIG_CRYPTO_LIB_AES_CCM 1
#define CONFIG_CRYPTO_LIB_AES_GCM 1
#define CONFIG_CRYPTO_LIB_GF128HASH 1
#define CONFIG_CRYPTO_LIB_ARC4 1
#define CONFIG_CRYPTO_LIB_UTILS 1

/* not (yet) built: MLD (Wi-Fi 7), CSME (MEI), debugfs, tracing, LEDs,
 * ACPI/UEFI tables, KUnit, wireless extensions, mesh, PM/WoWLAN,
 * IPv4/IPv6 address offload, thermal zones. */

#include <linux/kconfig.h>

#endif
