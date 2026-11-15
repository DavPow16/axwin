/*
 * The boundary between the two halves of the shim.
 *
 * Everything below is implemented in lkpi/src/os/ against the NT kernel
 * (ntddk.h) and called from Linux-side code in lkpi/src/linux/. Only
 * plain C types cross this line, so the header compiles in both worlds.
 * Opaque NT objects live in caller-provided storage whose size is
 * checked by lkpi/src/abi-check.c.
 *
 * IRQL is passed around as "unsigned char"; time as signed 64-bit
 * counts of 100 ns (NT units).
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#ifndef LKPI_OS_H
#define LKPI_OS_H

#define LKPI_OS_DISPATCH_LEVEL	2
#ifdef __x86_64__
#define LKPI_OS_KEVENT_SIZE	24
#define LKPI_OS_KTIMER_SIZE	64
#define LKPI_OS_KDPC_SIZE	80	/* KDPC + {fn, ctx} */
#else
#define LKPI_OS_KEVENT_SIZE	16
#define LKPI_OS_KTIMER_SIZE	40
#define LKPI_OS_KDPC_SIZE	40	/* KDPC + {fn, ctx} */
#endif

/*
 * No plain long in this interface: on x64 the Linux side is compiled with
 * a 64-bit long (tools/lp64.py) and the Windows side with a 32-bit one.
 */
typedef __SIZE_TYPE__ lkpi_os_size_t;
typedef unsigned long long lkpi_os_u64;
typedef long long lkpi_os_s64;

/* ---- memory ---- */
void *lkpi_os_pool_alloc(lkpi_os_size_t size);		/* non-paged, 8-byte aligned */
void lkpi_os_pool_free(void *p);
/* physically contiguous, cached, below max_phys (inclusive); page aligned */
void *lkpi_os_contig_alloc(lkpi_os_size_t size, lkpi_os_u64 max_phys);
void lkpi_os_contig_free(void *p, lkpi_os_size_t size);
lkpi_os_u64 lkpi_os_virt_to_phys(const void *va);
void *lkpi_os_map_io(lkpi_os_u64 phys, lkpi_os_size_t len);	/* uncached */
void lkpi_os_unmap_io(void *va, lkpi_os_size_t len);
lkpi_os_size_t lkpi_os_total_pages(void);

/* ---- IRQL, CPUs, spin locks ---- */
unsigned char lkpi_os_irql(void);
unsigned char lkpi_os_raise_dispatch(void);		/* returns previous IRQL */
void lkpi_os_lower(unsigned char irql);
unsigned int lkpi_os_cpu(void);
unsigned int lkpi_os_cpu_count(void);

/* ---- events (storage: LKPI_OS_KEVENT_SIZE bytes, 8-aligned) ---- */
void lkpi_os_event_init(void *kevent, int signaled);	/* auto-reset */
void lkpi_os_event_set(void *kevent);
void lkpi_os_event_clear(void *kevent);
/* timeout < 0: forever. Returns 1 if signaled, 0 on timeout. PASSIVE/APC only. */
int lkpi_os_event_wait(void *kevent, lkpi_os_s64 timeout_100ns);

/* ---- threads ---- */
typedef void (*lkpi_os_thread_fn)(void *ctx);
void *lkpi_os_thread_create(lkpi_os_thread_fn fn, void *ctx);	/* NULL on failure */
void lkpi_os_thread_join(void *thread);		/* waits, then releases the handle */
void *lkpi_os_thread_self(void);		/* KTHREAD pointer, unique per thread */
void lkpi_os_yield(void);
void lkpi_os_sleep(lkpi_os_s64 interval_100ns);	/* PASSIVE only */
void lkpi_os_stall_us(unsigned int us);	/* busy wait, any IRQL */

/* ---- timers + DPCs (storage per LKPI_OS_*_SIZE, 8-aligned) ---- */
typedef void (*lkpi_os_cb)(void *ctx);
void lkpi_os_dpc_init(void *kdpc, lkpi_os_cb fn, void *ctx);
int lkpi_os_dpc_queue(void *kdpc);		/* 1 if newly queued */
int lkpi_os_dpc_remove(void *kdpc);		/* 1 if it was queued */
void lkpi_os_timer_init(void *ktimer);
/* due: relative 100 ns; period_ms 0 = one-shot. Returns 1 if it was already set. */
int lkpi_os_timer_set(void *ktimer, void *kdpc, lkpi_os_s64 due_100ns, unsigned int period_ms);
int lkpi_os_timer_cancel(void *ktimer);		/* 1 if it was set */
void lkpi_os_flush_dpcs(void);			/* wait until DPCs queued so far have run */
/* run fn(ctx) once on every CPU at DISPATCH_LEVEL and wait; used for RCU */
void lkpi_os_run_on_each_cpu(lkpi_os_cb fn, void *ctx);

/* ---- time ---- */
lkpi_os_u64 lkpi_os_interrupt_time(void);	/* monotonic, 100 ns since boot */
lkpi_os_u64 lkpi_os_system_time(void);		/* UTC, 100 ns since 1601 */
lkpi_os_u64 lkpi_os_perf_counter(lkpi_os_u64 *freq);
void lkpi_os_set_timer_resolution_1ms(int enable);

/* ---- files (PASSIVE only) ---- */
/* Reads the whole file "<firmware dir>\<name>" into pool memory. */
int lkpi_os_read_firmware(const char *name, void **data, lkpi_os_size_t *len);
/* Writes a crash dump next to the firmware ("<name>"), best effort. */
int lkpi_os_write_dump(const char *name, const void *data, lkpi_os_size_t len);

/* ---- debug output ---- */
void lkpi_os_print(int level, const char *msg);	/* level: Linux loglevel 0-7 */
void lkpi_os_break(void);			/* debugger break if attached */
void lkpi_os_bugcheck(const char *file, int line) __attribute__((noreturn));

/* ---- PCI bus glue, supplied by the front end (WDM or NDIS) ---- */
struct lkpi_os_pci_bar {
	lkpi_os_u64	phys;
	lkpi_os_u64	len;
	int		is_mem;
};
typedef int (*lkpi_os_isr_fn)(void *ctx);	/* returns 1 if the interrupt was ours */
struct lkpi_os_pci_glue {
	void		*ctx;
	unsigned int	bus, devfn;
	struct lkpi_os_pci_bar bar[6];
	unsigned int	irq_vector;		/* opaque cookie used as Linux irq number */
	unsigned int	irq_msi_capable;	/* 0 on XP */
	unsigned int	no_link_pm;		/* turn off PCIe ASPM and clock PM on the card */
	int  (*cfg_read)(void *ctx, unsigned int off, void *buf, unsigned int len);
	int  (*cfg_write)(void *ctx, unsigned int off, const void *buf, unsigned int len);
	int  (*irq_connect)(void *ctx, lkpi_os_isr_fn isr, void *isr_ctx);
	void (*irq_disconnect)(void *ctx);
	/* run fn(arg) synchronized with the ISR (KeSynchronizeExecution) */
	void (*irq_sync)(void *ctx, lkpi_os_cb fn, void *arg);
	void *os_device;			/* PDEVICE_OBJECT (FDO) */
};

/* Linux side entry points called by the front end */
int lkpi_init(void);				/* once, from DriverEntry */
void lkpi_exit(void);
void *lkpi_pci_attach(const struct lkpi_os_pci_glue *glue);	/* probe; NULL if no driver */
void lkpi_pci_detach(void *pdev);
/* standby: unbind the driver (card about to lose power) / restore the
 * PCI config and bind it again; the driver re-creates its interfaces */
int lkpi_pci_power_down(void *pdev);
int lkpi_pci_power_up(void *pdev);

#endif
