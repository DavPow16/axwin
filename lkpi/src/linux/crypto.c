// SPDX-License-Identifier: GPL-2.0-only
/*
 * The named transforms mac80211 allocates through the kernel crypto API,
 * implemented on top of the generic C crypto library (lib/crypto/aes.c):
 *
 *   ccm(aes)  CCMP-128/256 software fallback      (aead_api.c)
 *   gcm(aes)  GCMP and BIP-GMAC software fallback (aead_api.c, aes_gmac.c)
 *   ctr(aes)  FILS AES-SIV                        (fils_aead.c)
 *
 * With iwlwifi the hardware normally does CCMP/GCMP itself; these paths
 * run only for keys the firmware could not take. Requests are synchronous.
 * Scatterlists are gathered into one linear buffer, processed and
 * scattered back, which is simple and plenty fast for the fallback path.
 */
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/scatterlist.h>
#include <crypto/aead.h>
#include <crypto/skcipher.h>
#include <crypto/aes.h>
#include <crypto/aes-ccm.h>
#include <crypto/aes-ctr.h>
#include <crypto/aes-gcm.h>

enum lkpi_aead_kind { LKPI_AEAD_CCM, LKPI_AEAD_GCM };

struct crypto_aead {
	enum lkpi_aead_kind kind;
	unsigned int authsize;
	u8 key[AES_MAX_KEY_SIZE];
	unsigned int keylen;
	bool ready;
	union {
		struct aes_ccm_key ccm;
		struct aes_gcm_key gcm;
	} k;
};

struct crypto_aead *crypto_alloc_aead(const char *alg_name, u32 type, u32 mask)
{
	struct crypto_aead *tfm;
	enum lkpi_aead_kind kind;

	(void)type; (void)mask;
	if (!strcmp(alg_name, "ccm(aes)"))
		kind = LKPI_AEAD_CCM;
	else if (!strcmp(alg_name, "gcm(aes)"))
		kind = LKPI_AEAD_GCM;
	else
		return ERR_PTR(-ENOENT);

	tfm = kzalloc(sizeof(*tfm), GFP_KERNEL);
	if (!tfm)
		return ERR_PTR(-ENOMEM);
	tfm->kind = kind;
	tfm->authsize = 16;
	return tfm;
}

void crypto_free_aead(struct crypto_aead *tfm)
{
	if (!IS_ERR_OR_NULL(tfm))
		kfree_sensitive(tfm);
}

/* The library binds the tag length into the key, so (re)prepare lazily. */
static int lkpi_aead_prepare(struct crypto_aead *tfm)
{
	int ret;

	if (!tfm->keylen)
		return -ENOKEY;
	if (tfm->kind == LKPI_AEAD_CCM)
		ret = aes_ccm_preparekey(&tfm->k.ccm, tfm->key, tfm->keylen, tfm->authsize);
	else
		ret = aes_gcm_preparekey(&tfm->k.gcm, tfm->key, tfm->keylen, tfm->authsize);
	tfm->ready = !ret;
	return ret;
}

int crypto_aead_setkey(struct crypto_aead *tfm, const u8 *key, unsigned int keylen)
{
	if (aes_check_keylen(keylen))
		return -EINVAL;
	memcpy(tfm->key, key, keylen);
	tfm->keylen = keylen;
	return lkpi_aead_prepare(tfm);
}

int crypto_aead_setauthsize(struct crypto_aead *tfm, unsigned int authsize)
{
	if (authsize < 4 || authsize > 16)
		return -EINVAL;
	tfm->authsize = authsize;
	return tfm->keylen ? lkpi_aead_prepare(tfm) : 0;
}

unsigned int crypto_aead_authsize(struct crypto_aead *tfm)
{
	return tfm->authsize;
}

static size_t sg_total(struct scatterlist *sg)
{
	size_t n = 0;

	for (; sg; sg = sg_next(sg))
		n += sg->length;
	return n;
}

/*
 * Crypto API layout: src = AD || text [|| tag on decrypt],
 * dst = AD || text [|| tag on encrypt]; cryptlen counts text (+ tag on
 * decrypt). The IV format follows the API: for ccm(aes) iv[0] = L - 1 and
 * the nonce is iv[1 .. 15 - L]; for gcm(aes) it is the 12-byte nonce.
 */
static int lkpi_aead_crypt(struct aead_request *req, bool enc)
{
	struct crypto_aead *tfm = req->tfm;
	unsigned int as = tfm->authsize;
	size_t textlen, inlen, outlen, nsrc;
	u8 *buf, *ad, *text, *tag;
	int ret = 0;

	if (!tfm->ready)
		return -ENOKEY;
	if (!enc && req->cryptlen < as)
		return -EINVAL;
	textlen = enc ? req->cryptlen : req->cryptlen - as;
	inlen = req->assoclen + req->cryptlen;
	outlen = req->assoclen + textlen + as;
	nsrc = sg_total(req->src);
	if (nsrc < inlen || sg_total(req->dst) < (enc ? outlen : req->assoclen + textlen))
		return -EINVAL;

	buf = kmalloc(outlen, GFP_ATOMIC);
	if (!buf)
		return -ENOMEM;
	sg_copy_to_buffer(req->src, sg_nents(req->src), buf, inlen);
	ad = buf;
	text = buf + req->assoclen;
	tag = text + textlen;

	if (tfm->kind == LKPI_AEAD_CCM) {
		unsigned int l = req->iv[0] + 1;

		if (l < 2 || l > 8) {
			ret = -EINVAL;
			goto out;
		}
		if (enc)
			ret = aes_ccm_encrypt(text, text, textlen, tag, ad, req->assoclen,
					      req->iv + 1, 15 - l, &tfm->k.ccm);
		else
			ret = aes_ccm_decrypt(text, text, textlen, tag, ad, req->assoclen,
					      req->iv + 1, 15 - l, &tfm->k.ccm);
	} else {
		if (enc)
			aes_gcm_encrypt(text, text, textlen, tag, ad, req->assoclen,
					req->iv, &tfm->k.gcm);
		else
			ret = aes_gcm_decrypt(text, text, textlen, tag, ad, req->assoclen,
					      req->iv, &tfm->k.gcm);
	}
	if (ret)
		goto out;
	sg_copy_from_buffer(req->dst, sg_nents(req->dst), buf,
			    enc ? outlen : req->assoclen + textlen);
out:
	kfree_sensitive(buf);
	return ret;
}

int crypto_aead_encrypt(struct aead_request *req)
{
	return lkpi_aead_crypt(req, true);
}

int crypto_aead_decrypt(struct aead_request *req)
{
	return lkpi_aead_crypt(req, false);
}

struct crypto_skcipher {
	struct aes_enckey key;
	bool ready;
};

struct crypto_skcipher *crypto_alloc_skcipher(const char *alg_name, u32 type, u32 mask)
{
	struct crypto_skcipher *tfm;

	(void)type; (void)mask;
	if (strcmp(alg_name, "ctr(aes)"))
		return ERR_PTR(-ENOENT);
	tfm = kzalloc(sizeof(*tfm), GFP_KERNEL);
	return tfm ? tfm : ERR_PTR(-ENOMEM);
}

void crypto_free_skcipher(struct crypto_skcipher *tfm)
{
	if (!IS_ERR_OR_NULL(tfm))
		kfree_sensitive(tfm);
}

int crypto_skcipher_setkey(struct crypto_skcipher *tfm, const u8 *key, unsigned int keylen)
{
	int ret = aes_prepareenckey(&tfm->key, key, keylen);

	tfm->ready = !ret;
	return ret;
}

/* CTR mode: encryption and decryption are the same operation. */
static int lkpi_skcipher_ctr(struct skcipher_request *req)
{
	u8 *buf;

	if (!req->tfm->ready)
		return -ENOKEY;
	if (sg_total(req->src) < req->cryptlen || sg_total(req->dst) < req->cryptlen)
		return -EINVAL;
	buf = kmalloc(req->cryptlen ?: 1, GFP_ATOMIC);
	if (!buf)
		return -ENOMEM;
	sg_copy_to_buffer(req->src, sg_nents(req->src), buf, req->cryptlen);
	aes_ctr(buf, buf, req->cryptlen, req->iv, &req->tfm->key);
	sg_copy_from_buffer(req->dst, sg_nents(req->dst), buf, req->cryptlen);
	kfree_sensitive(buf);
	return 0;
}

int crypto_skcipher_encrypt(struct skcipher_request *req)
{
	return lkpi_skcipher_ctr(req);
}

int crypto_skcipher_decrypt(struct skcipher_request *req)
{
	return lkpi_skcipher_ctr(req);
}
