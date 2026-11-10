/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_CRYPTO_AEAD_H
#define LKPI_CRYPTO_AEAD_H

#include <linux/crypto.h>
#include <linux/scatterlist.h>

struct crypto_aead;	/* opaque; see lkpi/src/linux/crypto.c */

struct aead_request {
	struct crypto_aead *tfm;
	struct scatterlist *src, *dst;
	unsigned int cryptlen;
	unsigned int assoclen;
	u8 *iv;
};

struct crypto_aead *crypto_alloc_aead(const char *alg_name, u32 type, u32 mask);
void crypto_free_aead(struct crypto_aead *tfm);
int crypto_aead_setkey(struct crypto_aead *tfm, const u8 *key, unsigned int keylen);
int crypto_aead_setauthsize(struct crypto_aead *tfm, unsigned int authsize);
unsigned int crypto_aead_authsize(struct crypto_aead *tfm);
int crypto_aead_encrypt(struct aead_request *req);
int crypto_aead_decrypt(struct aead_request *req);
static inline unsigned int crypto_aead_reqsize(struct crypto_aead *tfm) { (void)tfm; return 0; }

static inline void aead_request_set_tfm(struct aead_request *req, struct crypto_aead *tfm)
{ req->tfm = tfm; }
static inline void aead_request_set_crypt(struct aead_request *req, struct scatterlist *src,
					  struct scatterlist *dst, unsigned int cryptlen, u8 *iv)
{ req->src = src; req->dst = dst; req->cryptlen = cryptlen; req->iv = iv; }
static inline void aead_request_set_ad(struct aead_request *req, unsigned int assoclen)
{ req->assoclen = assoclen; }

#endif
