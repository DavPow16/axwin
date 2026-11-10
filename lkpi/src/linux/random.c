// SPDX-License-Identifier: GPL-2.0-only
/*
 * get_random_*: xoshiro128** mixed with the CPU timestamp counter on every
 * call. Good enough for what the wireless stack draws (scan MAC
 * randomization, sequence numbers, cookies, hash seeds).
 *
 * NOT a cryptographic generator. Key-exchange nonces come from the
 * supplicant in the front end, which must use a proper CSPRNG (on XP:
 * RtlGenRandom/CryptGenRandom in user mode).
 */
#include <linux/kernel.h>
#include <linux/random.h>
#include <linux/spinlock.h>
#include <linux/jiffies.h>

static DEFINE_SPINLOCK(rng_lock);
static u32 rng_s[4];
static bool rng_seeded;

static inline u64 rdtsc64(void)
{
	u32 lo, hi;

	__asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
	return ((u64)hi << 32) | lo;
}

static inline u32 rotl32(u32 x, int k) { return (x << k) | (x >> (32 - k)); }

static u32 xoshiro_next(void)
{
	u32 result = rotl32(rng_s[1] * 5, 7) * 9;
	u32 t = rng_s[1] << 9;

	rng_s[2] ^= rng_s[0];
	rng_s[3] ^= rng_s[1];
	rng_s[1] ^= rng_s[2];
	rng_s[0] ^= rng_s[3];
	rng_s[2] ^= t;
	rng_s[3] = rotl32(rng_s[3], 11);
	return result;
}

static void rng_mix(u64 v)
{
	rng_s[0] ^= (u32)v;
	rng_s[1] ^= (u32)(v >> 32);
	xoshiro_next();
}

static void rng_seed(void)
{
	int i;

	rng_s[0] = 0x9e3779b9;
	rng_s[1] = 0x243f6a88;
	rng_s[2] = 0xb7e15162;
	rng_s[3] = (u32)jiffies;
	/* timestamp jitter across a few dozen rounds */
	for (i = 0; i < 64; i++)
		rng_mix(rdtsc64() * 0x9e3779b97f4a7c15ULL);
	rng_seeded = true;
}

void get_random_bytes(void *buf, size_t len)
{
	unsigned long flags;
	u8 *p = buf;

	spin_lock_irqsave(&rng_lock, flags);
	if (!rng_seeded)
		rng_seed();
	rng_mix(rdtsc64());
	while (len) {
		u32 v = xoshiro_next();
		size_t n = min_t(size_t, len, sizeof(v));

		memcpy(p, &v, n);
		p += n;
		len -= n;
	}
	spin_unlock_irqrestore(&rng_lock, flags);
}

u32 get_random_u32(void)
{
	u32 v;

	get_random_bytes(&v, sizeof(v));
	return v;
}

u64 get_random_u64(void)
{
	u64 v;

	get_random_bytes(&v, sizeof(v));
	return v;
}
