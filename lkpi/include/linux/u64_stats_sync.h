/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_U64_STATS_SYNC_H
#define LKPI_LINUX_U64_STATS_SYNC_H

#include <linux/types.h>
#include <linux/compiler.h>
#include <asm/barrier.h>
/*
 * 32-bit: a sequence counter guards the 64-bit counters so readers never
 * see a torn value. Writers are serialized by their callers.
 */
struct u64_stats_sync { unsigned int seq; };
typedef struct { u64 v; } u64_stats_t;
static inline void u64_stats_init(struct u64_stats_sync *s) { s->seq = 0; }
static inline u64 u64_stats_read(const u64_stats_t *p) { return READ_ONCE(p->v); }
static inline void u64_stats_set(u64_stats_t *p, u64 val) { p->v = val; }
static inline void u64_stats_add(u64_stats_t *p, unsigned long val) { p->v += val; }
static inline void u64_stats_inc(u64_stats_t *p) { p->v++; }
static inline void u64_stats_update_begin(struct u64_stats_sync *s)
{ WRITE_ONCE(s->seq, s->seq + 1); smp_wmb(); }
static inline void u64_stats_update_end(struct u64_stats_sync *s)
{ smp_wmb(); WRITE_ONCE(s->seq, s->seq + 1); }
#define u64_stats_update_begin_irqsave(s) ({ u64_stats_update_begin(s); 0UL; })
#define u64_stats_update_end_irqrestore(s, f) do { (void)(f); u64_stats_update_end(s); } while (0)
static inline unsigned int u64_stats_fetch_begin(const struct u64_stats_sync *s)
{ unsigned int seq; while ((seq = READ_ONCE(s->seq)) & 1) cpu_relax(); smp_rmb(); return seq; }
static inline bool u64_stats_fetch_retry(const struct u64_stats_sync *s, unsigned int start)
{ smp_rmb(); return READ_ONCE(s->seq) != start; }

#endif
