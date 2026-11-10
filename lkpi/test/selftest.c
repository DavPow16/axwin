/*
 * Unit tests for the Linux-side shim runtime, run on the host against
 * host_os.c. Linux-side code: kernel headers from lkpi/include.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/sort.h>
#include <linux/bsearch.h>
#include <linux/bitmap.h>
#include <linux/skbuff.h>
#include <linux/workqueue.h>
#include <linux/mutex.h>
#include <linux/completion.h>
#include <linux/wait.h>
#include <linux/timer.h>
#include <linux/hrtimer.h>
#include <linux/rcupdate.h>
#include <linux/dmapool.h>
#include <linux/device.h>
#include <linux/percpu.h>
#include <linux/interrupt.h>
#include <linux/scatterlist.h>
#include <linux/errno.h>
#include <net/checksum.h>

static int fails, checks;
extern int lkpi_test_quiet;

#define CHECK(cond) do {							\
	checks++;								\
	if (!(cond)) {								\
		fails++;							\
		pr_err("CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #cond);	\
	}									\
} while (0)

#define CHECK_STR(got, want) do {						\
	checks++;								\
	if (strcmp((got), (want))) {						\
		fails++;							\
		pr_err("CHECK failed %s:%d: got \"%s\" want \"%s\"\n",		\
		       __FILE__, __LINE__, (got), (want));			\
	}									\
} while (0)

static void test_printf(void)
{
	char b[128];
	u8 mac[6] = { 0x00, 0x1b, 0x21, 0xab, 0xcd, 0xef };
	u8 ip[4] = { 192, 168, 1, 20 };
	u8 uuid[16] = { 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0,
			0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef };
	u64 dma = 0x12345678abcULL;
	int n;

	snprintf(b, sizeof(b), "%d %u %x %X %o", -42, 42u, 0xbeef, 0xbeef, 8);
	CHECK_STR(b, "-42 42 beef BEEF 10");
	snprintf(b, sizeof(b), "[%5d|%-5d|%05d|%+d|% d]", 42, 42, 42, 42, 42);
	CHECK_STR(b, "[   42|42   |00042|+42| 42]");
	snprintf(b, sizeof(b), "%lld %llu %llx", -1234567890123LL, 18446744073709551615ULL, 0xdeadbeefcafeULL);
	CHECK_STR(b, "-1234567890123 18446744073709551615 deadbeefcafe");
	snprintf(b, sizeof(b), "%zu %zd %lu %ld %hhx %hx", (size_t)7, (ssize_t)-7, 9ul, -9l, 0x1ff, 0x1ffff);
	CHECK_STR(b, "7 -7 9 -9 ff ffff");
	snprintf(b, sizeof(b), "%s|%.3s|%6s|%-6s|%c%%", "hello", "hello", "ab", "ab", 'z');
	CHECK_STR(b, "hello|hel|    ab|ab    |z%");
	snprintf(b, sizeof(b), "%#x %#o %#08x %.4d %*d %-*d|", 255, 8, 255, 7, 4, 1, 3, 2);
	CHECK_STR(b, "0xff 010 0x0000ff 0007    1 2  |");
	snprintf(b, sizeof(b), "%pM %pm %pMR", mac, mac, mac);
	CHECK_STR(b, "00:1b:21:ab:cd:ef 001b21abcdef ef:cd:ab:21:1b:00");
	snprintf(b, sizeof(b), "%pI4 %*ph %*phN %3phC", ip, 4, ip, 2, ip, mac);
	CHECK_STR(b, "192.168.1.20 c0 a8 01 14 c0a8 00:1b:21");
	snprintf(b, sizeof(b), "%pUb", uuid);
	CHECK_STR(b, "12345678-9abc-def0-0123-456789abcdef");
	snprintf(b, sizeof(b), "%pUl", uuid);
	CHECK_STR(b, "78563412-bc9a-f0de-0123-456789abcdef");
	snprintf(b, sizeof(b), "%pad", &dma);
	CHECK_STR(b, "0x0000012345678abc");
	snprintf(b, sizeof(b), "%pe %pe", ERR_PTR(-ENOMEM), ERR_PTR(-9999));
	CHECK_STR(b, "-ENOMEM -9999");
	snprintf(b, sizeof(b), "%s", (char *)NULL);
	CHECK_STR(b, "(null)");
	n = snprintf(b, 5, "%s", "abcdefgh");
	CHECK(n == 8);
	CHECK_STR(b, "abcd");
	n = scnprintf(b, 5, "%s", "abcdefgh");
	CHECK(n == 4);
	CHECK(snprintf(NULL, 0, "%d", 12345) == 5);
	{
		char *p = kasprintf(GFP_KERNEL, "%s-%d", "wlan", 3);

		CHECK(p && !strcmp(p, "wlan-3"));
		kfree(p);
	}
}

static void test_va_format_inner(char *b, size_t sz, const char *fmt, ...)
{
	struct va_format vaf;
	va_list args;

	va_start(args, fmt);
	vaf.fmt = fmt;
	vaf.va = &args;
	snprintf(b, sz, "<%pV>", &vaf);
	va_end(args);
}

static void test_va_format(void)
{
	char b[64];

	test_va_format_inner(b, sizeof(b), "%s=%d", "x", 5);
	CHECK_STR(b, "<x=5>");
}

static void test_strings(void)
{
	char b[8];
	unsigned int u;
	int i;
	u8 u8v;
	bool bo;
	char ov[16] = "0123456789";

	CHECK(strscpy(b, "abc", sizeof(b)) == 3);
	CHECK(strscpy(b, "abcdefghij", sizeof(b)) == -E2BIG && !strcmp(b, "abcdefg"));
	CHECK(strscpy(b, "xy") == 2 && !strcmp(b, "xy"));
	CHECK(strlcpy(b, "abcdefghij", sizeof(b)) == 10 && !strcmp(b, "abcdefg"));
	memmove(ov + 2, ov, 5);
	CHECK(!memcmp(ov, "0101234789", 10));
	memmove(ov, ov + 2, 5);
	CHECK(!memcmp(ov, "0123434789", 10));
	CHECK(kstrtouint("0x1f", 0, &u) == 0 && u == 31);
	CHECK(kstrtouint("17\n", 10, &u) == 0 && u == 17);
	CHECK(kstrtouint("17x", 10, &u) == -EINVAL);
	CHECK(kstrtoint("-12", 0, &i) == 0 && i == -12);
	CHECK(kstrtou8("256", 10, &u8v) == -ERANGE);
	CHECK(kstrtobool("on", &bo) == 0 && bo);
	CHECK(kstrtobool("0", &bo) == 0 && !bo);
	CHECK(strcmp("abc", "abd") < 0 && strncmp("abc", "abd", 2) == 0);
	CHECK(strcasecmp("HeLLo", "hello") == 0);
	CHECK(!strcmp(strstr("hello world", "o w"), "o world"));
	CHECK(strrchr("a/b/c", '/')[1] == 'c');
	CHECK(match_string((const char *[]){ "a", "bb", "ccc" }, 3, "bb") == 1);
	strcpy(ov, "  pad  ");
	CHECK(!strcmp(strim(ov), "pad"));
	{
		u8 bin[3];

		CHECK(hex2bin(bin, "a1B2c3", 3) == 0 && bin[0] == 0xa1 && bin[1] == 0xb2 && bin[2] == 0xc3);
		CHECK(hex2bin(bin, "zz", 1) == -EINVAL);
	}
}

static int cmp_ints(const void *a, const void *b)
{
	return *(const int *)a - *(const int *)b;
}

static void test_sort_search_bits(void)
{
	int v[] = { 9, 3, 7, 1, 8, 2, 6, 4, 5, 0 }, key = 6, *hit, i;
	DECLARE_BITMAP(bm, 100);
	unsigned long bit, n = 0;

	sort(v, ARRAY_SIZE(v), sizeof(int), cmp_ints, NULL);
	for (i = 0; i < 10; i++)
		CHECK(v[i] == i);
	hit = bsearch(&key, v, ARRAY_SIZE(v), sizeof(int), cmp_ints);
	CHECK(hit && *hit == 6);
	key = 42;
	CHECK(!bsearch(&key, v, ARRAY_SIZE(v), sizeof(int), cmp_ints));

	bitmap_zero(bm, 100);
	__set_bit(3, bm);
	__set_bit(31, bm);
	__set_bit(32, bm);
	__set_bit(99, bm);
	CHECK(find_first_bit(bm, 100) == 3);
	CHECK(find_next_bit(bm, 100, 4) == 31);
	CHECK(find_next_bit(bm, 100, 33) == 99);
	CHECK(find_next_bit(bm, 99, 33) == 99);	/* size limit */
	CHECK(find_last_bit(bm, 100) == 99);
	CHECK(find_first_zero_bit(bm, 100) == 0);
	for_each_set_bit(bit, bm, 100)
		n++;
	CHECK(n == 4);
	CHECK(bitmap_weight(bm, 100) == 4);
	CHECK(hweight32(0xf0f0) == 8 && fls(0x80) == 8 && __ffs(0x80) == 7);
}

static void test_mem(void)
{
	u8 *p = kmalloc(10, GFP_KERNEL), *q;
	struct kmem_cache *c;
	int *pc, cpu;

	CHECK(p && ksize(p) == 10);
	memset(p, 0x5a, 10);
	q = krealloc(p, 100, GFP_KERNEL | __GFP_ZERO);
	CHECK(q && q[9] == 0x5a && q[10] == 0 && q[99] == 0);
	kfree(q);
	p = kzalloc(64, GFP_KERNEL);
	CHECK(p && !memchr_inv(p, 0, 64));
	kfree(p);
	c = kmem_cache_create("t", 24, 64, 0, NULL);
	p = kmem_cache_alloc(c, GFP_KERNEL);
	CHECK(p && IS_ALIGNED((unsigned long)p, 64));
	kmem_cache_free(c, p);
	kmem_cache_destroy(c);
	pc = alloc_percpu(int);
	CHECK(pc != NULL);
	for_each_possible_cpu(cpu)
		*per_cpu_ptr(pc, cpu) = cpu;
	CHECK(*per_cpu_ptr(pc, 5) == 5 && per_cpu_ptr(pc, 1) != per_cpu_ptr(pc, 0));
	free_percpu(pc);
	{
		struct page *pg = alloc_pages(GFP_KERNEL | __GFP_ZERO, 2);

		CHECK(pg && page_address(pg) && IS_ALIGNED((unsigned long)page_address(pg), PAGE_SIZE));
		CHECK(virt_to_page((u8 *)page_address(pg) + 3 * PAGE_SIZE + 5) == pg);
		get_page(pg);
		put_page(pg);
		__free_pages(pg, 2);
	}
}

static int devres_order[3], devres_n;
static void devres_act(void *d) { devres_order[devres_n++] = (int)(long)d; }

static void test_devres(void)
{
	struct device dev = {};

	spin_lock_init(&dev.devres_lock);
	INIT_LIST_HEAD(&dev.devres_head);
	CHECK(devm_kzalloc(&dev, 100, GFP_KERNEL) != NULL);
	devm_add_action(&dev, devres_act, (void *)1L);
	devm_add_action(&dev, devres_act, (void *)2L);
	CHECK(!strcmp(devm_kasprintf(&dev, GFP_KERNEL, "n%d", 5), "n5"));
	lkpi_devres_release_all(&dev);
	CHECK(devres_n == 2 && devres_order[0] == 2 && devres_order[1] == 1);
	CHECK(list_empty(&dev.devres_head));
}

static void test_skb(void)
{
	struct sk_buff *skb = alloc_skb(256, GFP_KERNEL), *c, *cp;
	struct sk_buff_head q;
	struct page *pg;
	u8 tmp[64], *h;
	int i;

	CHECK(skb && skb->len == 0 && skb_tailroom(skb) >= 256);
	skb_reserve(skb, 32);
	memcpy(skb_put(skb, 10), "0123456789", 10);
	CHECK(skb->len == 10 && skb_headroom(skb) == 32);
	memcpy(skb_push(skb, 2), "ab", 2);
	CHECK(skb->len == 12 && !memcmp(skb->data, "ab0123", 6));
	CHECK(skb_pull(skb, 2) && !memcmp(skb->data, "0123", 4));
	skb->priority = 5;

	/* clone shares data; expanding the clone must un-share it */
	c = skb_clone(skb, GFP_ATOMIC);
	CHECK(c && c->data == skb->data && skb_cloned(skb) && skb_cloned(c));
	CHECK(pskb_expand_head(c, 64, 0, GFP_ATOMIC) == 0);
	CHECK(c->data != skb->data && !skb_cloned(c) && !skb_cloned(skb));
	c->data[0] = 'X';
	CHECK(skb->data[0] == '0' && c->len == 10 && skb_headroom(c) >= 96);
	kfree_skb(c);

	cp = skb_copy(skb, GFP_ATOMIC);
	CHECK(cp && cp->len == 10 && !memcmp(cp->data, "0123456789", 10) && cp->priority == 5);
	kfree_skb(cp);

	/* paged data: 10 linear + 3 x 100 in a page */
	pg = alloc_page(GFP_KERNEL);
	for (i = 0; i < 300; i++)
		((u8 *)page_address(pg))[i] = i & 0xff;
	get_page(pg);			/* one reference per frag; keep ours */
	get_page(pg);
	get_page(pg);
	skb_add_rx_frag(skb, 0, pg, 0, 100, 100);
	skb_add_rx_frag(skb, 1, pg, 100, 100, 100);
	skb_add_rx_frag(skb, 2, pg, 200, 100, 100);
	CHECK(skb->len == 310 && skb->data_len == 300 && skb_headlen(skb) == 10);
	CHECK(skb_copy_bits(skb, 105, tmp, 10) == 0 && tmp[0] == 95 && tmp[9] == 104);
	h = skb_header_pointer(skb, 150, 8, tmp);
	CHECK(h == tmp && tmp[0] == 140);
	CHECK(pskb_may_pull(skb, 160));
	CHECK(skb_headlen(skb) == 160 && skb_shinfo(skb)->nr_frags == 2 &&
	      skb->data[159] == 149 && skb_frag_off(&skb_shinfo(skb)->frags[0]) == 150);
	CHECK(skb->len == 310);
	CHECK(pskb_trim(skb, 220) == 0 && skb->len == 220 && skb_shinfo(skb)->nr_frags == 2);
	CHECK(skb_linearize(skb) == 0 && !skb_is_nonlinear(skb) && skb->len == 220 &&
	      skb->data[219] == (209 & 0xff));
	CHECK(page_count(pg) == 1);	/* both frag refs dropped */
	put_page(pg);

	CHECK(skb_pad(skb, 1000) == 0);	/* grows the tail; data unchanged */
	CHECK(skb->len == 220);

	skb_queue_head_init(&q);
	skb_queue_tail(&q, skb);
	skb_queue_tail(&q, alloc_skb(10, GFP_KERNEL));
	CHECK(skb_queue_len(&q) == 2 && skb_peek(&q) == skb);
	CHECK(skb_dequeue(&q) == skb && skb_queue_len(&q) == 1);
	skb_queue_purge(&q);
	CHECK(skb_queue_empty(&q));
	kfree_skb(skb);
}

static void test_csum(void)
{
	/* classic example IPv4 header, checksum 0xb861 */
	u8 iph[20] = { 0x45, 0x00, 0x00, 0x73, 0x00, 0x00, 0x40, 0x00, 0x40, 0x11,
		       0x00, 0x00, 0xc0, 0xa8, 0x00, 0x01, 0xc0, 0xa8, 0x00, 0xc7 };
	__sum16 s = ip_fast_csum(iph, 5);

	CHECK(s == htons(0xb861));
	iph[10] = 0xb8;
	iph[11] = 0x61;
	CHECK(ip_fast_csum(iph, 5) == 0);
}

/* ---- concurrency ---- */

static DEFINE_MUTEX(t_mutex);
static int t_counter;
static atomic_t t_done;
static DECLARE_WAIT_QUEUE_HEAD(t_wq);

static void mutex_work(struct work_struct *w)
{
	int i;

	for (i = 0; i < 2000; i++) {
		mutex_lock(&t_mutex);
		t_counter++;
		mutex_unlock(&t_mutex);
	}
	atomic_inc(&t_done);
	wake_up_all(&t_wq);
	kfree(w);
}

static int order_log[8], order_n;
static struct work_struct order_w[4];
static void order_fn(struct work_struct *w)
{
	order_log[order_n++] = w - order_w;
	msleep(2);
}

static struct completion t_comp;
static void comp_work(struct work_struct *w)
{
	(void)w;
	msleep(20);
	complete(&t_comp);
}
static DECLARE_WORK(t_comp_work, comp_work);

static atomic_t dw_ran;
static unsigned long dw_jiffies;
static void dw_fn(struct work_struct *w)
{
	(void)w;
	dw_jiffies = jiffies;
	atomic_inc(&dw_ran);
}
static DECLARE_DELAYED_WORK(t_dw, dw_fn);

static atomic_t timer_hits;
static struct timer_list t_timer;
static void timer_fn(struct timer_list *t)
{
	(void)t;
	CHECK(in_atomic());		/* timers run at DISPATCH */
	atomic_inc(&timer_hits);
}

static atomic_t hrt_hits;
static enum hrtimer_restart hrt_fn(struct hrtimer *t)
{
	if (atomic_inc_return(&hrt_hits) < 3) {
		hrtimer_forward_now(t, ms_to_ktime(5));
		return HRTIMER_RESTART;
	}
	return HRTIMER_NORESTART;
}

static atomic_t tl_hits;
static void tl_fn(struct tasklet_struct *t)
{
	(void)t;
	atomic_inc(&tl_hits);
}

static void rcu_cb(struct rcu_head *h)
{
	(void)h;
	atomic_inc(&t_done);
}

static void test_concurrency(void)
{
	struct workqueue_struct *owq;
	unsigned long start;
	long ret;
	int i;
	DEFINE_SPINLOCK(sl);
	struct hrtimer hrt;
	struct tasklet_struct tl;
	struct rcu_head rh;
	struct { struct rcu_head rcu; int x; } *obj;

	/* spinlock + atomic sections nest and unwind out of order */
	CHECK(!in_atomic());
	spin_lock(&sl);
	rcu_read_lock();
	CHECK(in_atomic());
	spin_unlock(&sl);
	CHECK(in_atomic());
	rcu_read_unlock();
	CHECK(!in_atomic());

	/* mutex under contention from 4 workers on 2 queues */
	atomic_set(&t_done, 0);
	for (i = 0; i < 4; i++) {
		struct work_struct *w = kzalloc(sizeof(*w), GFP_KERNEL);

		INIT_WORK(w, mutex_work);
		queue_work(i & 1 ? system_unbound_wq : system_wq, w);
	}
	ret = wait_event_timeout(t_wq, atomic_read(&t_done) == 4, 10 * HZ);
	CHECK(ret > 0 && t_counter == 8000);

	/* wait_event_timeout really times out */
	start = jiffies;
	ret = wait_event_timeout(t_wq, false, msecs_to_jiffies(50));
	CHECK(ret == 0 && time_after_eq(jiffies, start + 45));

	/* ordered workqueue keeps order */
	owq = alloc_ordered_workqueue("ordered", 0);
	CHECK(owq != NULL);
	for (i = 0; i < 4; i++) {
		INIT_WORK(&order_w[i], order_fn);
		queue_work(owq, &order_w[i]);
	}
	CHECK(!queue_work(owq, &order_w[3]) || true);	/* may or may not be pending */
	flush_workqueue(owq);
	CHECK(order_n >= 4 && order_log[0] == 0 && order_log[1] == 1 && order_log[2] == 2 && order_log[3] == 3);
	destroy_workqueue(owq);

	/* completion with timeout, and then a real one */
	init_completion(&t_comp);
	CHECK(wait_for_completion_timeout(&t_comp, msecs_to_jiffies(5)) == 0);
	schedule_work(&t_comp_work);
	CHECK(wait_for_completion_timeout(&t_comp, 5 * HZ) > 0);
	CHECK(!completion_done(&t_comp));

	/* delayed work: cancel before it runs, then let one run */
	atomic_set(&dw_ran, 0);
	CHECK(schedule_delayed_work(&t_dw, msecs_to_jiffies(30)));
	CHECK(!schedule_delayed_work(&t_dw, msecs_to_jiffies(30)));	/* already pending */
	CHECK(cancel_delayed_work_sync(&t_dw));
	msleep(60);
	CHECK(atomic_read(&dw_ran) == 0);
	start = jiffies;
	schedule_delayed_work(&t_dw, msecs_to_jiffies(30));
	msleep(100);
	CHECK(atomic_read(&dw_ran) == 1 && time_after_eq(dw_jiffies, start + 25));
	flush_delayed_work(&t_dw);

	/* timers */
	timer_setup(&t_timer, timer_fn, 0);
	mod_timer(&t_timer, jiffies + msecs_to_jiffies(10));
	CHECK(timer_pending(&t_timer));
	msleep(60);
	CHECK(atomic_read(&timer_hits) == 1 && !timer_pending(&t_timer));
	mod_timer(&t_timer, jiffies + msecs_to_jiffies(30));
	CHECK(timer_delete_sync(&t_timer) == 1);
	msleep(60);
	CHECK(atomic_read(&timer_hits) == 1);

	/* hrtimer restarting itself twice */
	hrtimer_setup(&hrt, hrt_fn, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	hrtimer_start(&hrt, ms_to_ktime(5), HRTIMER_MODE_REL);
	msleep(100);
	CHECK(atomic_read(&hrt_hits) == 3 && !hrtimer_active(&hrt));
	hrtimer_cancel(&hrt);

	/* tasklet */
	tasklet_setup(&tl, tl_fn);
	tasklet_schedule(&tl);
	msleep(20);
	CHECK(atomic_read(&tl_hits) == 1);
	tasklet_kill(&tl);

	/* RCU callbacks run after a grace period */
	atomic_set(&t_done, 0);
	call_rcu(&rh, rcu_cb);
	obj = kzalloc(sizeof(*obj), GFP_KERNEL);
	kfree_rcu(obj, rcu);
	rcu_barrier();
	CHECK(atomic_read(&t_done) == 1);
	synchronize_rcu();
}

static void test_dma_pool(void)
{
	struct device dev = {};
	u64 mask = DMA_BIT_MASK(32);
	struct dma_pool *p;
	dma_addr_t a[40];
	void *v[40];
	int i;

	dev.dma_mask = &mask;
	dev.coherent_dma_mask = mask;
	p = dma_pool_create("t", &dev, 200, 64, 1024);
	CHECK(p != NULL);
	for (i = 0; i < 40; i++) {
		v[i] = dma_pool_alloc(p, GFP_KERNEL, &a[i]);
		CHECK(v[i] && IS_ALIGNED(a[i], 64) && (a[i] / 1024) == ((a[i] + 199) / 1024));
	}
	for (i = 0; i < 40; i++)
		dma_pool_free(p, v[i], a[i]);
	dma_pool_destroy(p);
	{
		dma_addr_t h;
		u8 *c = dma_alloc_coherent(&dev, 100, &h, GFP_KERNEL);

		CHECK(c && h && !memchr_inv(c, 0, 100));
		dma_free_coherent(&dev, 100, c, h);
	}
}

static void test_sg(void)
{
	struct scatterlist sg[3];
	char out[16] = {};
	char a[] = "hello", b[] = "world";

	sg_init_table(sg, 3);
	sg_set_buf(&sg[0], a, 5);
	sg_set_buf(&sg[1], b, 5);
	sg_mark_end(&sg[1]);
	CHECK(sg_nents(sg) == 2);
	CHECK(sg_copy_to_buffer(sg, 2, out, 10) == 10 && !memcmp(out, "helloworld", 10));
	CHECK(sg_pcopy_from_buffer(sg, 2, "XY", 2, 4) == 2 && a[4] == 'X' && b[0] == 'Y');
}

int lkpi_selftest(void)
{
	lkpi_test_quiet = 1;
	test_printf();
	test_va_format();
	test_strings();
	test_sort_search_bits();
	test_mem();
	test_devres();
	test_skb();
	test_csum();
	test_dma_pool();
	test_sg();
	test_concurrency();
	pr_err("selftest: %d checks\n", checks);
	return fails;
}
