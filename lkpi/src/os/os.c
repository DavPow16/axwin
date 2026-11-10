/*
 * NT implementation of the lkpi OS primitives (see lkpi/include/lkpi/os.h).
 * Windows-side code: includes ntddk.h, never Linux headers.
 * Everything here must exist in the Windows XP kernel exports.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <ntddk.h>
#include <lkpi/os.h>

#define AXW_TAG 0x41787778u	/* 'xwxA' */

/* ------------------------------------------------------------------ */
/* memory                                                              */

void *lkpi_os_pool_alloc(lkpi_os_size_t size)
{
	return ExAllocatePoolWithTag(NonPagedPool, size ? size : 1, AXW_TAG);
}

void lkpi_os_pool_free(void *p)
{
	if (p)
		ExFreePoolWithTag(p, AXW_TAG);
}

void *lkpi_os_contig_alloc(lkpi_os_size_t size, lkpi_os_u64 max_phys)
{
	PHYSICAL_ADDRESS lo, hi, boundary;

	lo.QuadPart = 0;
	hi.QuadPart = (LONGLONG)max_phys;
	boundary.QuadPart = 0;
	return MmAllocateContiguousMemorySpecifyCache(size, lo, hi, boundary, MmCached);
}

void lkpi_os_contig_free(void *p, lkpi_os_size_t size)
{
	if (p)
		MmFreeContiguousMemorySpecifyCache(p, size, MmCached);
}

lkpi_os_u64 lkpi_os_virt_to_phys(const void *va)
{
	return (lkpi_os_u64)MmGetPhysicalAddress((PVOID)va).QuadPart;
}

void *lkpi_os_map_io(lkpi_os_u64 phys, lkpi_os_size_t len)
{
	PHYSICAL_ADDRESS pa;

	pa.QuadPart = (LONGLONG)phys;
	return MmMapIoSpace(pa, len, MmNonCached);
}

void lkpi_os_unmap_io(void *va, lkpi_os_size_t len)
{
	if (va)
		MmUnmapIoSpace(va, len);
}

unsigned long lkpi_os_total_pages(void)
{
	/* No cheap, XP-compatible query; only used for sizing heuristics. */
	return (512UL << 20) >> PAGE_SHIFT;
}

/* ------------------------------------------------------------------ */
/* IRQL and CPUs                                                       */

unsigned char lkpi_os_irql(void)
{
	return KeGetCurrentIrql();
}

unsigned char lkpi_os_raise_dispatch(void)
{
	KIRQL old;

	KeRaiseIrql(DISPATCH_LEVEL, &old);
	return old;
}

void lkpi_os_lower(unsigned char irql)
{
	KeLowerIrql(irql);
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"	/* PCR read via fs: */
unsigned int lkpi_os_cpu(void)
{
	return KeGetCurrentProcessorNumber();
}
#pragma GCC diagnostic pop

unsigned int lkpi_os_cpu_count(void)
{
	KAFFINITY a = KeQueryActiveProcessors();
	unsigned int n = 0;

	while (a) {
		n += a & 1;
		a >>= 1;
	}
	return n ? n : 1;
}

/* ------------------------------------------------------------------ */
/* events                                                              */

void lkpi_os_event_init(void *kevent, int signaled)
{
	KeInitializeEvent((PKEVENT)kevent, SynchronizationEvent, signaled ? TRUE : FALSE);
}

void lkpi_os_event_set(void *kevent)
{
	KeSetEvent((PKEVENT)kevent, IO_NO_INCREMENT, FALSE);
}

void lkpi_os_event_clear(void *kevent)
{
	KeClearEvent((PKEVENT)kevent);
}

int lkpi_os_event_wait(void *kevent, lkpi_os_s64 timeout_100ns)
{
	LARGE_INTEGER t;
	NTSTATUS st;

	if (timeout_100ns < 0) {
		st = KeWaitForSingleObject(kevent, Executive, KernelMode, FALSE, NULL);
	} else {
		t.QuadPart = -timeout_100ns;	/* relative */
		st = KeWaitForSingleObject(kevent, Executive, KernelMode, FALSE, &t);
	}
	return st == STATUS_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* threads                                                             */

struct axw_thread_start {
	lkpi_os_thread_fn fn;
	void *ctx;
};

static VOID NTAPI axw_thread_entry(PVOID arg)
{
	struct axw_thread_start s = *(struct axw_thread_start *)arg;

	ExFreePoolWithTag(arg, AXW_TAG);
	s.fn(s.ctx);
	PsTerminateSystemThread(STATUS_SUCCESS);
}

void *lkpi_os_thread_create(lkpi_os_thread_fn fn, void *ctx)
{
	struct axw_thread_start *s;
	HANDLE h;
	PVOID obj = NULL;
	NTSTATUS st;

	s = ExAllocatePoolWithTag(NonPagedPool, sizeof(*s), AXW_TAG);
	if (!s)
		return NULL;
	s->fn = fn;
	s->ctx = ctx;
	st = PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL,
				  axw_thread_entry, s);
	if (!NT_SUCCESS(st)) {
		ExFreePoolWithTag(s, AXW_TAG);
		return NULL;
	}
	st = ObReferenceObjectByHandle(h, THREAD_ALL_ACCESS, NULL, KernelMode, &obj, NULL);
	ZwClose(h);
	return NT_SUCCESS(st) ? obj : NULL;
}

void lkpi_os_thread_join(void *thread)
{
	if (!thread)
		return;
	KeWaitForSingleObject(thread, Executive, KernelMode, FALSE, NULL);
	ObDereferenceObject(thread);
}

void *lkpi_os_thread_self(void)
{
	return PsGetCurrentThread();
}

void lkpi_os_yield(void)
{
	LARGE_INTEGER t;

	t.QuadPart = 0;
	KeDelayExecutionThread(KernelMode, FALSE, &t);
}

void lkpi_os_sleep(lkpi_os_s64 interval_100ns)
{
	LARGE_INTEGER t;

	t.QuadPart = -interval_100ns;
	KeDelayExecutionThread(KernelMode, FALSE, &t);
}

void lkpi_os_stall_us(unsigned long us)
{
	/* KeStallExecutionProcessor is documented for <= 50 us at a time */
	while (us > 50) {
		KeStallExecutionProcessor(50);
		us -= 50;
	}
	if (us)
		KeStallExecutionProcessor(us);
}

/* ------------------------------------------------------------------ */
/* DPCs and timers                                                     */

struct axw_dpc {
	KDPC dpc;
	lkpi_os_cb fn;
	void *ctx;
};

static VOID NTAPI axw_dpc_entry(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2)
{
	struct axw_dpc *d = ctx;

	(void)dpc; (void)a1; (void)a2;
	d->fn(d->ctx);
}

void lkpi_os_dpc_init(void *kdpc, lkpi_os_cb fn, void *ctx)
{
	struct axw_dpc *d = kdpc;

	d->fn = fn;
	d->ctx = ctx;
	KeInitializeDpc(&d->dpc, axw_dpc_entry, d);
}

int lkpi_os_dpc_queue(void *kdpc)
{
	return KeInsertQueueDpc(&((struct axw_dpc *)kdpc)->dpc, NULL, NULL) ? 1 : 0;
}

int lkpi_os_dpc_remove(void *kdpc)
{
	return KeRemoveQueueDpc(&((struct axw_dpc *)kdpc)->dpc) ? 1 : 0;
}

void lkpi_os_timer_init(void *ktimer)
{
	KeInitializeTimer((PKTIMER)ktimer);
}

int lkpi_os_timer_set(void *ktimer, void *kdpc, lkpi_os_s64 due_100ns, unsigned long period_ms)
{
	LARGE_INTEGER due;

	due.QuadPart = due_100ns > 0 ? -due_100ns : -1;	/* relative; at least 100 ns */
	return KeSetTimerEx((PKTIMER)ktimer, due, (LONG)period_ms,
			    &((struct axw_dpc *)kdpc)->dpc) ? 1 : 0;
}

int lkpi_os_timer_cancel(void *ktimer)
{
	return KeCancelTimer((PKTIMER)ktimer) ? 1 : 0;
}

/*
 * Run fn on every CPU: one DPC per processor, targeted, then wait.
 * DPC queues are FIFO, so this also flushes previously queued
 * (normal-importance) DPCs, and proves that every CPU has left any
 * DISPATCH_LEVEL section it was in -- an RCU grace period.
 */
struct axw_each_cpu {
	KDPC		dpc;
	lkpi_os_cb	fn;
	void		*ctx;
	volatile LONG	*remaining;
	PKEVENT		done;
};

static VOID NTAPI axw_each_cpu_entry(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2)
{
	struct axw_each_cpu *e = ctx;

	(void)dpc; (void)a1; (void)a2;
	if (e->fn)
		e->fn(e->ctx);
	if (InterlockedDecrement(e->remaining) == 0)
		KeSetEvent(e->done, IO_NO_INCREMENT, FALSE);
}

void lkpi_os_run_on_each_cpu(lkpi_os_cb fn, void *ctx)
{
	KAFFINITY active = KeQueryActiveProcessors();
	struct axw_each_cpu *e;
	volatile LONG remaining = 0;
	KEVENT done;
	unsigned int i, n = 0;

	for (i = 0; i < sizeof(KAFFINITY) * 8; i++)
		if (active & ((KAFFINITY)1 << i))
			n++;
	e = ExAllocatePoolWithTag(NonPagedPool, sizeof(*e) * n, AXW_TAG);
	if (!e)
		return;		/* best effort; callers retry via synchronize paths */
	KeInitializeEvent(&done, NotificationEvent, FALSE);
	remaining = n;
	n = 0;
	for (i = 0; i < sizeof(KAFFINITY) * 8; i++) {
		if (!(active & ((KAFFINITY)1 << i)))
			continue;
		e[n].fn = fn;
		e[n].ctx = ctx;
		e[n].remaining = &remaining;
		e[n].done = &done;
		KeInitializeDpc(&e[n].dpc, axw_each_cpu_entry, &e[n]);
		KeSetTargetProcessorDpc(&e[n].dpc, (CCHAR)i);
		KeInsertQueueDpc(&e[n].dpc, NULL, NULL);
		n++;
	}
	KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
	ExFreePoolWithTag(e, AXW_TAG);
}

void lkpi_os_flush_dpcs(void)
{
	lkpi_os_run_on_each_cpu(NULL, NULL);
}

/* ------------------------------------------------------------------ */
/* time                                                                */

lkpi_os_u64 lkpi_os_interrupt_time(void)
{
	return KeQueryInterruptTime();
}

lkpi_os_u64 lkpi_os_system_time(void)
{
	LARGE_INTEGER t;

	KeQuerySystemTime(&t);
	return t.QuadPart;
}

lkpi_os_u64 lkpi_os_perf_counter(lkpi_os_u64 *freq)
{
	LARGE_INTEGER f, c;

	c = KeQueryPerformanceCounter(&f);
	if (freq)
		*freq = f.QuadPart;
	return c.QuadPart;
}

void lkpi_os_set_timer_resolution_1ms(int enable)
{
	ExSetTimerResolution(10000, enable ? TRUE : FALSE);
}

/* ------------------------------------------------------------------ */
/* files                                                               */

#define AXW_FW_DIR L"\\SystemRoot\\System32\\drivers\\axwin\\"
#define AXW_MAX_NAME 128

static int axw_make_path(const char *name, WCHAR *buf, USHORT buflen, UNICODE_STRING *us)
{
	static const WCHAR dir[] = AXW_FW_DIR;
	USHORT i, n = sizeof(dir) / sizeof(WCHAR) - 1;

	if (n >= buflen)
		return -36;	/* -ENAMETOOLONG */
	RtlCopyMemory(buf, dir, n * sizeof(WCHAR));
	for (i = 0; name[i]; i++) {
		char c = name[i];

		if (n + 1 >= buflen)
			return -36;
		if (c == '/')
			c = '\\';
		if ((unsigned char)c < 0x20 || c == ':' || (c == '.' && name[i + 1] == '.'))
			return -22;	/* -EINVAL: keep inside the firmware dir */
		buf[n++] = (WCHAR)(unsigned char)c;
	}
	buf[n] = 0;
	us->Buffer = buf;
	us->Length = n * sizeof(WCHAR);
	us->MaximumLength = (n + 1) * sizeof(WCHAR);
	return 0;
}

int lkpi_os_read_firmware(const char *name, void **data, lkpi_os_size_t *len)
{
	WCHAR path[sizeof(AXW_FW_DIR) / sizeof(WCHAR) + AXW_MAX_NAME];
	UNICODE_STRING us;
	OBJECT_ATTRIBUTES oa;
	IO_STATUS_BLOCK iosb;
	FILE_STANDARD_INFORMATION fsi;
	HANDLE h;
	NTSTATUS st;
	void *buf;
	int rc;

	*data = NULL;
	*len = 0;
	if (KeGetCurrentIrql() != PASSIVE_LEVEL)
		return -11;	/* -EAGAIN: file I/O needs PASSIVE_LEVEL */
	rc = axw_make_path(name, path, sizeof(path) / sizeof(WCHAR), &us);
	if (rc)
		return rc;
	InitializeObjectAttributes(&oa, &us, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
	st = ZwCreateFile(&h, GENERIC_READ | SYNCHRONIZE, &oa, &iosb, NULL,
			  FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OPEN,
			  FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
	if (!NT_SUCCESS(st))
		return -2;	/* -ENOENT */
	st = ZwQueryInformationFile(h, &iosb, &fsi, sizeof(fsi), FileStandardInformation);
	if (!NT_SUCCESS(st) || fsi.EndOfFile.HighPart || fsi.EndOfFile.LowPart > (64u << 20)) {
		ZwClose(h);
		return -27;	/* -EFBIG */
	}
	buf = ExAllocatePoolWithTag(NonPagedPool, fsi.EndOfFile.LowPart + 1, AXW_TAG);
	if (!buf) {
		ZwClose(h);
		return -12;	/* -ENOMEM */
	}
	st = ZwReadFile(h, NULL, NULL, NULL, &iosb, buf, fsi.EndOfFile.LowPart, NULL, NULL);
	ZwClose(h);
	if (!NT_SUCCESS(st) || iosb.Information != fsi.EndOfFile.LowPart) {
		ExFreePoolWithTag(buf, AXW_TAG);
		return -5;	/* -EIO */
	}
	*data = buf;
	*len = fsi.EndOfFile.LowPart;
	return 0;
}

int lkpi_os_write_dump(const char *name, const void *data, lkpi_os_size_t len)
{
	WCHAR path[sizeof(AXW_FW_DIR) / sizeof(WCHAR) + AXW_MAX_NAME];
	UNICODE_STRING us;
	OBJECT_ATTRIBUTES oa;
	IO_STATUS_BLOCK iosb;
	HANDLE h;
	NTSTATUS st;
	int rc;

	if (KeGetCurrentIrql() != PASSIVE_LEVEL)
		return -11;
	rc = axw_make_path(name, path, sizeof(path) / sizeof(WCHAR), &us);
	if (rc)
		return rc;
	InitializeObjectAttributes(&oa, &us, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
	st = ZwCreateFile(&h, GENERIC_WRITE | SYNCHRONIZE, &oa, &iosb, NULL,
			  FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF,
			  FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
	if (!NT_SUCCESS(st))
		return -5;
	st = ZwWriteFile(h, NULL, NULL, NULL, &iosb, (PVOID)data, (ULONG)len, NULL, NULL);
	ZwClose(h);
	return NT_SUCCESS(st) ? 0 : -5;
}

/* ------------------------------------------------------------------ */
/* debug                                                               */

void lkpi_os_print(int level, const char *msg)
{
	/*
	 * DPFLTR_ERROR_LEVEL is the only level shown by default (DbgView,
	 * WinDbg) on every Windows version, so use it for everything up to
	 * KERN_INFO; KERN_DEBUG goes to the trace level.
	 */
	ULONG l = level <= 6 ? DPFLTR_ERROR_LEVEL : DPFLTR_TRACE_LEVEL;

	DbgPrintEx(DPFLTR_IHVNETWORK_ID, l, "axwin: %s", msg);
}

void lkpi_os_break(void)
{
}

void lkpi_os_bugcheck(const char *file, int line)
{
	DbgPrintEx(DPFLTR_IHVNETWORK_ID, DPFLTR_ERROR_LEVEL, "axwin: BUG at %s:%d\n", file, line);
	KeBugCheckEx(0x0AF10000, (ULONG_PTR)line, (ULONG_PTR)file, 0, 0);
}
