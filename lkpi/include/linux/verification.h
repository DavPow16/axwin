/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_VERIFICATION_H
#define LKPI_LINUX_VERIFICATION_H

#define VERIFYING_UNSPECIFIED_SIGNATURE 0
#define VERIFY_USE_SECONDARY_KEYRING ((void *)1UL)
struct key;
static inline int verify_pkcs7_signature(const void *data, size_t len, const void *sig, size_t sig_len,
	struct key *keys, int usage, int (*view)(void *, const void *, size_t, size_t), void *ctx)
{ (void)data; (void)len; (void)sig; (void)sig_len; (void)keys; (void)usage; (void)view; (void)ctx; return -ENOKEY; }

#endif
