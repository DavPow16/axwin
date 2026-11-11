/*
 * Host "probe" test: runs the real iwlwifi PCIe probe, firmware load and
 * the alive test op mode against a fake AX210 (config space in an array,
 * registers in plain memory). There is no device behind it, so the
 * firmware never answers; the point is to exercise the shim on every
 * path up to the ALIVE wait and back out through remove, under UBSan.
 *
 * Usage: LKPI_FW_DIR=<dir with iwlwifi-ty-a0-gf-a0-89.ucode> probe
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include "lkpi/os.h"

extern void *lkpi_test_mmio;
extern lkpi_os_u64 lkpi_test_mmio_phys;
extern int lkpi_test_quiet;
extern int lkpi_test_live_allocs;
extern int lkpi_test_track;
extern void lkpi_test_dump_leaks(void);
extern void pci_stop_and_remove_bus_device(void *pdev);	/* struct pci_dev * */


static unsigned char cfg[4096];
static int irq_connected;
static lkpi_os_isr_fn test_isr;
static void *test_isr_ctx;

static int cfg_read(void *ctx, unsigned int off, void *buf, unsigned int len)
{
	(void)ctx;
	if (off + len > 256)
		return 0;	/* like XP: no extended config space */
	memcpy(buf, cfg + off, len);
	return len;
}

static int cfg_write(void *ctx, unsigned int off, const void *buf, unsigned int len)
{
	(void)ctx;
	if (off + len > 256)
		return 0;
	memcpy(cfg + off, buf, len);
	return len;
}

static int irq_connect(void *ctx, lkpi_os_isr_fn isr, void *isr_ctx)
{
	(void)ctx;
	test_isr = isr;
	test_isr_ctx = isr_ctx;
	irq_connected = 1;
	return 0;
}

static void irq_disconnect(void *ctx)
{
	(void)ctx;
	irq_connected = 0;
}

static void irq_sync(void *ctx, lkpi_os_cb fn, void *arg)
{
	(void)ctx;
	fn(arg);
}

/*
 * Minimal register model: a thread that reacts to a few control bits
 * the way the MAC does, so probe and power-up get past their polls.
 * Everything else behaves as plain memory.
 */
static volatile unsigned int *sim_regs;

static void *sim_main(void *a)
{
	(void)a;
	for (;;) {
		volatile unsigned int *r = sim_regs;
		unsigned int gp = r[0x024 / 4], rst = r[0x020 / 4];

		if (rst & 0x80) {			/* CSR_RESET SW_RESET */
			r[0x024 / 4] = 0;
			r[0x020 / 4] = rst & ~0x80;
			continue;
		}
		if ((rst & 0x200) && !(rst & 0x100))	/* STOP_MASTER -> MASTER_DISABLED */
			r[0x020 / 4] = rst | 0x100;
		/* INIT_DONE or MAC_ACCESS_REQ -> MAC_CLOCK_READY */
		if ((gp & 0xc) && !(gp & 0x1))
			r[0x024 / 4] = gp | 0x1;
		else if (!(gp & 0xc) && (gp & 0x1))
			r[0x024 / 4] = gp & ~0x1;
		gp = r[0x024 / 4];
		if (!(gp & (1u << 27)))			/* RF kill switch: radio enabled */
			r[0x024 / 4] = gp | (1u << 27);
		usleep(20);
	}
	return NULL;
}

static void put16(int off, unsigned v) { cfg[off] = v; cfg[off + 1] = v >> 8; }
static unsigned get32(int off) { return cfg[off] | cfg[off + 1] << 8 | cfg[off + 2] << 16 | (unsigned)cfg[off + 3] << 24; }
static void put32(int off, unsigned v) { put16(off, v & 0xffff); put16(off + 2, v >> 16); }

/*
 * PROBE_CYCLE: the card resets itself (memory decoding off, BAR0
 * cleared), the driver reports it gone and lkpi rebuilds it; then a
 * standby cycle. Returns nonzero on failure.
 */
static int probe_cycle(void *pdev)
{
	int bad = 0;

	cfg[0x04] = cfg[0x05] = 0;		/* command */
	memset(cfg + 0x10, 0, 4);
	cfg[0x10] = 0x04;			/* BAR0: 64-bit, address 0 */
	irq_connected = 0;
	pci_stop_and_remove_bus_device(pdev);
	/* re-probed when the interrupt is connected again (the fake card's
	 * firmware never answers, and iwlwifi lets go of it seconds later) */
	{
		int i;

		for (i = 0; i < 300 && !irq_connected; i++)
			usleep(10000);
	}
	fprintf(stderr, "probe: after reset: command %04x, BAR0 %08x, irq %s\n",
		get32(0x04) & 0xffff, get32(0x10), irq_connected ? "connected" : "NOT connected");
	if (!(get32(0x04) & 0x2) || get32(0x10) != 0xfe000004 || !irq_connected)
		bad = 1;
	sleep(6);	/* firmware wait and release */

	lkpi_pci_power_down(pdev);
	fprintf(stderr, "probe: power down: irq %s\n", irq_connected ? "STILL connected" : "released");
	bad |= irq_connected;
	sleep(1);
	bad |= lkpi_pci_power_up(pdev) != 0;
	fprintf(stderr, "probe: power up: irq %s\n", irq_connected ? "connected" : "NOT connected");
	bad |= !irq_connected;
	sleep(6);
	return bad;
}

int main(void)
{
	struct lkpi_os_pci_glue g;
	unsigned int *regs;
	void *pdev;
	int before, leaked, foreign_bad = 0, cycle_bad = 0;

	/* default: Intel AX210 160MHz, subsystem 8086:0024; override with
	 * PROBE_DEV / PROBE_SUB / PROBE_HWREV (hex) to model other cards */
	unsigned int dev = getenv("PROBE_DEV") ? strtoul(getenv("PROBE_DEV"), NULL, 16) : 0x2725;
	unsigned int sub = getenv("PROBE_SUB") ? strtoul(getenv("PROBE_SUB"), NULL, 16) : 0x0024;
	unsigned int hwrev = getenv("PROBE_HWREV") ? strtoul(getenv("PROBE_HWREV"), NULL, 16) : 0x420;
	unsigned int rfid = getenv("PROBE_RFID") ? strtoul(getenv("PROBE_RFID"), NULL, 16) : 0x10d000;

	put16(0x00, 0x8086);
	put16(0x02, dev);
	put16(0x06, 0x0010);			/* status: capability list */
	put32(0x08, 0x02800000 | 0x1a);		/* class 0280 (network other), rev 1a */
	put32(0x10, 0xfe000004);		/* BAR0: 64-bit memory */
	put16(0x2c, 0x8086);
	put16(0x2e, sub);
	cfg[0x34] = 0x40;			/* capability pointer */
	cfg[0x40] = 0x10;			/* PCIe capability */
	cfg[0x41] = 0x00;

	regs = calloc(1, 0x4000);
	regs[0x028 / 4] = hwrev;		/* CSR_HW_REV (0x420: MAC type TY) */
	regs[0x09c / 4] = rfid;			/* CSR_HW_RF_ID (0x10d000: RF type GF) */
	lkpi_test_mmio = regs;
	sim_regs = regs;
	{
		pthread_t t;

		pthread_create(&t, NULL, sim_main, NULL);
	}
	lkpi_test_mmio_phys = 0xfe000000;

	memset(&g, 0, sizeof(g));
	g.bus = 3;
	g.devfn = 0;
	g.bar[0].phys = 0xfe000000;
	g.bar[0].len = 0x4000;
	g.bar[0].is_mem = 1;
	g.irq_vector = 17;
	g.cfg_read = cfg_read;
	g.cfg_write = cfg_write;
	g.irq_connect = irq_connect;
	g.irq_disconnect = irq_disconnect;
	g.irq_sync = irq_sync;

	if (lkpi_init()) {
		fprintf(stderr, "lkpi_init failed\n");
		return 2;
	}
	sleep(1);	/* let start-up work settle before taking the baseline */
	before = lkpi_test_live_allocs;
	lkpi_test_track = 1;
	pdev = lkpi_pci_attach(&g);
	fprintf(stderr, "probe: lkpi_pci_attach -> %s, irq %s\n",
		pdev ? "bound" : "no driver", irq_connected ? "connected" : "not connected");
	if (pdev && test_isr) {
		/* a foreign interrupt on a shared line: NIC has nothing pending */
		unsigned int mask_before = regs[0x00c / 4];
		int claimed;

		regs[0x008 / 4] = 0;			/* CSR_INT */
		claimed = test_isr(test_isr_ctx);
		fprintf(stderr, "probe: foreign interrupt %s, INT_MASK %s\n",
			claimed ? "CLAIMED (bad)" : "passed on",
			regs[0x00c / 4] == mask_before ? "untouched" : "CHANGED (bad)");
		if (claimed || regs[0x00c / 4] != mask_before)
			foreign_bad = 1;
	}
	sleep(6);	/* firmware load + alive wait (2 s) + teardown run in workers */
	if (pdev && getenv("PROBE_CYCLE"))
		cycle_bad = probe_cycle(pdev);
	if (pdev)
		lkpi_pci_detach(pdev);
	sleep(1);	/* deferred frees (RCU, work items) */
	leaked = lkpi_test_live_allocs - before;
	if (leaked)
		lkpi_test_dump_leaks();
	fprintf(stderr, "probe: detached, irq %s, %d allocation(s) not freed\n",
		irq_connected ? "STILL connected" : "released", leaked);
	fflush(stderr);
	/* PROBE_MAX_LEAK: tolerate known upstream leaks (see Makefile) */
	_exit(pdev && !irq_connected && !foreign_bad && !cycle_bad &&
	      leaked <= (getenv("PROBE_MAX_LEAK") ? atoi(getenv("PROBE_MAX_LEAK")) : 0) ? 0 : 1);
}
