/*
 * Host (Linux user-space, 32-bit) implementation of lkpi/os.h, so the
 * Linux-side shim runtime can be unit tested without Windows.
 *
 * Model: every host thread is its own "CPU". IRQL is thread-local.
 * DPCs run on one dedicated thread at DISPATCH_LEVEL; timers are
 * polled by another thread every 200 us.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>
#include "lkpi/os.h"

static __thread unsigned char t_irql;
static __thread int t_cpu = -1;
static int next_cpu;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

/* ---- memory ---- */
int lkpi_test_live_allocs;	/* pool + contiguous blocks outstanding */

/* leak tracking: who allocated each live block (2 frames up) */
#define TRACK_MAX 65536
static struct { void *p; void *caller[3]; } track[TRACK_MAX];
static pthread_mutex_t track_lock = PTHREAD_MUTEX_INITIALIZER;
int lkpi_test_track;

static void track_add(void *p, void *c0, void *c1, void *c2)
{
	int i;

	if (!lkpi_test_track)
		return;
	pthread_mutex_lock(&track_lock);
	for (i = 0; i < TRACK_MAX; i++)
		if (!track[i].p) {
			track[i].p = p;
			track[i].caller[0] = c0;
			track[i].caller[1] = c1;
			track[i].caller[2] = c2;
			break;
		}
	pthread_mutex_unlock(&track_lock);
}

static void track_del(void *p)
{
	int i;

	pthread_mutex_lock(&track_lock);
	for (i = 0; i < TRACK_MAX; i++)
		if (track[i].p == p) {
			track[i].p = NULL;
			break;
		}
	pthread_mutex_unlock(&track_lock);
}

void lkpi_test_dump_leaks(void)
{
	int i;

	for (i = 0; i < TRACK_MAX; i++)
		if (track[i].p)
			fprintf(stderr, "leak %p from %p <- %p <- %p\n", track[i].p,
				track[i].caller[0], track[i].caller[1], track[i].caller[2]);
}

void *lkpi_os_pool_alloc(lkpi_os_size_t size)
{
	void *p = NULL;

	if (posix_memalign(&p, size >= 4096 ? 4096 : 8, size ? size : 1))
		return NULL;
	__atomic_add_fetch(&lkpi_test_live_allocs, 1, __ATOMIC_RELAXED);
	track_add(p, __builtin_return_address(0), __builtin_return_address(1),
		  __builtin_return_address(2));
	memset(p, 0xa5, size);		/* catch use of uninitialized memory */
	return p;
}
void lkpi_os_pool_free(void *p)
{
	if (p) {
		__atomic_sub_fetch(&lkpi_test_live_allocs, 1, __ATOMIC_RELAXED);
		track_del(p);
	}
	free(p);
}
void *lkpi_os_contig_alloc(lkpi_os_size_t size, lkpi_os_u64 max_phys)
{
	(void)max_phys;
	return lkpi_os_pool_alloc(size);
}
void lkpi_os_contig_free(void *p, lkpi_os_size_t size) { (void)size; lkpi_os_pool_free(p); }
lkpi_os_u64 lkpi_os_virt_to_phys(const void *va) { return (uintptr_t)va; }
/* tests can supply fake device registers for one physical address */
void *lkpi_test_mmio;
lkpi_os_u64 lkpi_test_mmio_phys;
void *lkpi_os_map_io(lkpi_os_u64 phys, lkpi_os_size_t len)
{
	if (lkpi_test_mmio && phys == lkpi_test_mmio_phys)
		return lkpi_test_mmio;
	return calloc(1, len);
}
void lkpi_os_unmap_io(void *va, lkpi_os_size_t len)
{
	(void)len;
	if (va != lkpi_test_mmio)
		free(va);
}
unsigned long lkpi_os_total_pages(void) { return 131072; }

/* ---- IRQL / CPUs ---- */
unsigned char lkpi_os_irql(void) { return t_irql; }
unsigned char lkpi_os_raise_dispatch(void)
{
	unsigned char o = t_irql;

	if (o > LKPI_OS_DISPATCH_LEVEL)
		abort();
	t_irql = LKPI_OS_DISPATCH_LEVEL;
	return o;
}
void lkpi_os_lower(unsigned char irql)
{
	if (irql > t_irql)
		abort();
	t_irql = irql;
}
unsigned int lkpi_os_cpu(void)
{
	if (t_cpu < 0) {
		pthread_mutex_lock(&g_lock);
		t_cpu = next_cpu++ % 32;
		pthread_mutex_unlock(&g_lock);
	}
	return t_cpu;
}
unsigned int lkpi_os_cpu_count(void) { return 32; }

/* ---- events ---- */
struct hev { pthread_mutex_t m; pthread_cond_t c; int sig; };

void lkpi_os_event_init(void *kevent, int signaled)
{
	struct hev *e = calloc(1, sizeof(*e));

	pthread_mutex_init(&e->m, NULL);
	pthread_cond_init(&e->c, NULL);
	e->sig = signaled;
	*(struct hev **)kevent = e;
}
void lkpi_os_event_set(void *kevent)
{
	struct hev *e = *(struct hev **)kevent;

	pthread_mutex_lock(&e->m);
	e->sig = 1;
	pthread_cond_signal(&e->c);
	pthread_mutex_unlock(&e->m);
}
void lkpi_os_event_clear(void *kevent)
{
	struct hev *e = *(struct hev **)kevent;

	pthread_mutex_lock(&e->m);
	e->sig = 0;
	pthread_mutex_unlock(&e->m);
}
int lkpi_os_event_wait(void *kevent, lkpi_os_s64 timeout_100ns)
{
	struct hev *e = *(struct hev **)kevent;
	struct timespec ts;
	int ok = 1;

	if (t_irql >= LKPI_OS_DISPATCH_LEVEL)
		abort();	/* sleeping at DISPATCH would bugcheck on Windows */
	clock_gettime(CLOCK_REALTIME, &ts);
	if (timeout_100ns >= 0) {
		long long ns = ts.tv_nsec + timeout_100ns * 100;

		ts.tv_sec += ns / 1000000000;
		ts.tv_nsec = ns % 1000000000;
	}
	pthread_mutex_lock(&e->m);
	while (!e->sig) {
		if (timeout_100ns < 0) {
			pthread_cond_wait(&e->c, &e->m);
		} else if (pthread_cond_timedwait(&e->c, &e->m, &ts) == ETIMEDOUT) {
			ok = e->sig;
			break;
		}
	}
	if (e->sig)
		e->sig = 0;	/* auto-reset */
	pthread_mutex_unlock(&e->m);
	return ok;
}

/* ---- threads ---- */
struct hthr { pthread_t t; lkpi_os_thread_fn fn; void *ctx; };

static void *thr_main(void *a)
{
	struct hthr *h = a;

	h->fn(h->ctx);
	return NULL;
}
void *lkpi_os_thread_create(lkpi_os_thread_fn fn, void *ctx)
{
	struct hthr *h = calloc(1, sizeof(*h));

	h->fn = fn;
	h->ctx = ctx;
	if (pthread_create(&h->t, NULL, thr_main, h)) {
		free(h);
		return NULL;
	}
	return h;
}
void lkpi_os_thread_join(void *thread)
{
	struct hthr *h = thread;

	if (h) {
		pthread_join(h->t, NULL);
		free(h);
	}
}
void *lkpi_os_thread_self(void) { return (void *)pthread_self(); }
void lkpi_os_yield(void) { sched_yield(); }
void lkpi_os_sleep(lkpi_os_s64 t)
{
	struct timespec ts = { t / 10000000, (t % 10000000) * 100 };

	nanosleep(&ts, NULL);
}
void lkpi_os_stall_us(unsigned long us) { usleep(us); }

/* ---- DPCs (one DPC thread) and timers (one polling thread) ---- */
struct hdpc {
	lkpi_os_cb fn;
	void *ctx;
	int queued;
	struct hdpc *next;
};
static pthread_mutex_t dpc_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t dpc_cond = PTHREAD_COND_INITIALIZER;
static struct hdpc *dpc_head, **dpc_tail = &dpc_head;
static pthread_t dpc_thread, timer_thread;
static int threads_started;

static void *dpc_main(void *a)
{
	(void)a;
	t_irql = LKPI_OS_DISPATCH_LEVEL;
	for (;;) {
		struct hdpc *d;

		pthread_mutex_lock(&dpc_lock);
		while (!dpc_head)
			pthread_cond_wait(&dpc_cond, &dpc_lock);
		d = dpc_head;
		dpc_head = d->next;
		if (!dpc_head)
			dpc_tail = &dpc_head;
		d->queued = 0;
		pthread_mutex_unlock(&dpc_lock);
		d->fn(d->ctx);
	}
	return NULL;
}

struct htimer {
	struct htimer *next;
	int armed;
	long long due_ns;
	unsigned long period_ms;
	void *kdpc;
};
static struct htimer *timers;

static long long now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void *timer_main(void *a)
{
	(void)a;
	for (;;) {
		struct htimer *t;
		long long n = now_ns();

		pthread_mutex_lock(&g_lock);
		for (t = timers; t; t = t->next) {
			if (!t->armed || t->due_ns > n)
				continue;
			if (t->period_ms)
				t->due_ns += t->period_ms * 1000000LL;
			else
				t->armed = 0;
			lkpi_os_dpc_queue(t->kdpc);
		}
		pthread_mutex_unlock(&g_lock);
		usleep(200);
	}
	return NULL;
}

static void start_threads(void)
{
	pthread_mutex_lock(&g_lock);
	if (!threads_started) {
		threads_started = 1;
		pthread_create(&dpc_thread, NULL, dpc_main, NULL);
		pthread_create(&timer_thread, NULL, timer_main, NULL);
	}
	pthread_mutex_unlock(&g_lock);
}

void lkpi_os_dpc_init(void *kdpc, lkpi_os_cb fn, void *ctx)
{
	struct hdpc *d = calloc(1, sizeof(*d));

	d->fn = fn;
	d->ctx = ctx;
	*(struct hdpc **)kdpc = d;
	start_threads();
}
int lkpi_os_dpc_queue(void *kdpc)
{
	struct hdpc *d = *(struct hdpc **)kdpc;
	int r = 0;

	pthread_mutex_lock(&dpc_lock);
	if (!d->queued) {
		d->queued = 1;
		d->next = NULL;
		*dpc_tail = d;
		dpc_tail = &d->next;
		pthread_cond_signal(&dpc_cond);
		r = 1;
	}
	pthread_mutex_unlock(&dpc_lock);
	return r;
}
int lkpi_os_dpc_remove(void *kdpc)
{
	struct hdpc *d = *(struct hdpc **)kdpc, **pp;
	int r = 0;

	pthread_mutex_lock(&dpc_lock);
	if (d->queued) {
		for (pp = &dpc_head; *pp; pp = &(*pp)->next)
			if (*pp == d) {
				*pp = d->next;
				break;
			}
		dpc_tail = &dpc_head;
		while (*dpc_tail)
			dpc_tail = &(*dpc_tail)->next;
		d->queued = 0;
		r = 1;
	}
	pthread_mutex_unlock(&dpc_lock);
	return r;
}
void lkpi_os_timer_init(void *ktimer)
{
	struct htimer *t = calloc(1, sizeof(*t));

	*(struct htimer **)ktimer = t;
	pthread_mutex_lock(&g_lock);
	t->next = timers;
	timers = t;
	pthread_mutex_unlock(&g_lock);
	start_threads();
}
int lkpi_os_timer_set(void *ktimer, void *kdpc, lkpi_os_s64 due, unsigned long period_ms)
{
	struct htimer *t = *(struct htimer **)ktimer;
	int was;

	pthread_mutex_lock(&g_lock);
	was = t->armed;
	t->kdpc = kdpc;
	t->due_ns = now_ns() + due * 100;
	t->period_ms = period_ms;
	t->armed = 1;
	pthread_mutex_unlock(&g_lock);
	return was;
}
int lkpi_os_timer_cancel(void *ktimer)
{
	struct htimer *t = *(struct htimer **)ktimer;
	int was;

	pthread_mutex_lock(&g_lock);
	was = t->armed;
	t->armed = 0;
	pthread_mutex_unlock(&g_lock);
	return was;
}

struct each { lkpi_os_cb fn; void *ctx; void *ev; };
static void each_cb(void *a)
{
	struct each *e = a;

	if (e->fn)
		e->fn(e->ctx);
	lkpi_os_event_set(e->ev);
}
void lkpi_os_run_on_each_cpu(lkpi_os_cb fn, void *ctx)
{
	unsigned long long dpc[5] = {0}, ev[2] = {0};
	struct each e = { fn, ctx, ev };

	lkpi_os_event_init(ev, 0);
	lkpi_os_dpc_init(dpc, each_cb, &e);
	lkpi_os_dpc_queue(dpc);
	lkpi_os_event_wait(ev, -1);
}
void lkpi_os_flush_dpcs(void) { lkpi_os_run_on_each_cpu(NULL, NULL); }

/* ---- time ---- */
lkpi_os_u64 lkpi_os_interrupt_time(void) { return now_ns() / 100; }
lkpi_os_u64 lkpi_os_system_time(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_REALTIME, &ts);
	return 116444736000000000ULL + ts.tv_sec * 10000000ULL + ts.tv_nsec / 100;
}
lkpi_os_u64 lkpi_os_perf_counter(lkpi_os_u64 *freq)
{
	if (freq)
		*freq = 1000000000;
	return now_ns();
}
void lkpi_os_set_timer_resolution_1ms(int enable) { (void)enable; }

/* ---- files ---- */
int lkpi_os_read_firmware(const char *name, void **data, lkpi_os_size_t *len)
{
	char path[512];
	FILE *f;
	long n;

	snprintf(path, sizeof(path), "%s/%s", getenv("LKPI_FW_DIR") ? getenv("LKPI_FW_DIR") : ".", name);
	f = fopen(path, "rb");
	if (!f)
		return -2;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	*data = lkpi_os_pool_alloc(n + 1);
	*len = fread(*data, 1, n, f);
	fclose(f);
	return 0;
}
int lkpi_os_write_dump(const char *name, const void *data, lkpi_os_size_t len)
{
	(void)name; (void)data; (void)len;
	return 0;
}

/* ---- debug ---- */
int lkpi_test_quiet;
void lkpi_os_print(int level, const char *msg)
{
	if (!lkpi_test_quiet || level <= 3)
		fprintf(stderr, "[%d] %s", level, msg);
}
void lkpi_os_break(void) {}
void lkpi_os_bugcheck(const char *file, int line)
{
	fprintf(stderr, "BUGCHECK at %s:%d\n", file, line);
	abort();
}

