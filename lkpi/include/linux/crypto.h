/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_CRYPTO_H
#define LKPI_LINUX_CRYPTO_H

#include <linux/types.h>
#include <linux/err.h>
#include <linux/slab.h>
/*
 * The kernel's crypto API is not ported. The few transforms mac80211 asks
 * for by name (ccm(aes), gcm(aes), ctr(aes)) are mapped onto the generic C
 * crypto library in lkpi/src/linux/crypto.c.
 */
#define CRYPTO_ALG_ASYNC	0x00000080
#define CRYPTO_ALG_NEED_FALLBACK 0x00000100
#define CRYPTO_MAX_ALG_NAME	128
#define CRYPTO_MINALIGN		8
#define CRYPTO_MINALIGN_ATTR	__aligned(CRYPTO_MINALIGN)

#endif
