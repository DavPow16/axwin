/*
 * axbringup.sys: minimal WDM PnP function driver for hardware bring-up.
 *
 * Gives the Linux iwlwifi code (via lkpi) the device: memory BARs and
 * interrupt from the PnP resource lists, config space through the PCI
 * bus driver's BUS_INTERFACE_STANDARD. No network interface yet; the
 * Linux side logs to the kernel debugger (DbgView / WinDbg).
 *
 * Windows-side code: ntddk.h only, no Linux headers.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <ntddk.h>
#include <initguid.h>
#include <wdmguid.h>
#include <lkpi/os.h>

#define AXB_TAG 0x42787778u	/* 'xwxB' */

struct axb_dev {
	PDEVICE_OBJECT		self;
	PDEVICE_OBJECT		lower;
	PDEVICE_OBJECT		pdo;
	BUS_INTERFACE_STANDARD	bus;
	BOOLEAN			have_bus;
	PKINTERRUPT		intobj;
	ULONG			int_vector;
	KIRQL			int_irql;
	KAFFINITY		int_affinity;
	KINTERRUPT_MODE		int_mode;
	BOOLEAN			int_shared;
	BOOLEAN			have_int;
	lkpi_os_isr_fn		isr;
	void			*isr_ctx;
	void			*pdev;		/* struct pci_dev * from lkpi */
	BOOLEAN			started;
};

static int axb_lkpi_ok;

static void axb_log(const char *fmt, ULONG_PTR a, ULONG_PTR b)
{
	DbgPrintEx(DPFLTR_IHVNETWORK_ID, DPFLTR_ERROR_LEVEL, (PCSTR)fmt, a, b);
}

/* ------------------------------------------------------------------ */
/* glue callbacks for lkpi                                             */

static int axb_cfg_read(void *ctx, unsigned int off, void *buf, unsigned int len)
{
	struct axb_dev *d = ctx;

	if (!d->have_bus)
		return 0;
	return (int)d->bus.GetBusData(d->bus.Context, PCI_WHICHSPACE_CONFIG, buf, off, len);
}

static int axb_cfg_write(void *ctx, unsigned int off, const void *buf, unsigned int len)
{
	struct axb_dev *d = ctx;

	if (!d->have_bus)
		return 0;
	return (int)d->bus.SetBusData(d->bus.Context, PCI_WHICHSPACE_CONFIG, (PVOID)buf, off, len);
}

static BOOLEAN NTAPI axb_isr(PKINTERRUPT intobj, PVOID ctx)
{
	struct axb_dev *d = ctx;

	(void)intobj;
	return d->isr && d->isr(d->isr_ctx) ? TRUE : FALSE;
}

static int axb_irq_connect(void *ctx, lkpi_os_isr_fn isr, void *isr_ctx)
{
	struct axb_dev *d = ctx;
	NTSTATUS st;

	if (!d->have_int)
		return -19;	/* -ENODEV */
	if (d->intobj)
		return -16;	/* -EBUSY: one handler per device */
	d->isr = isr;
	d->isr_ctx = isr_ctx;
	st = IoConnectInterrupt(&d->intobj, axb_isr, d, NULL, d->int_vector,
				d->int_irql, d->int_irql, d->int_mode, d->int_shared,
				d->int_affinity, FALSE);
	if (!NT_SUCCESS(st)) {
		axb_log("axwin: IoConnectInterrupt failed 0x%08lx\n", st, 0);
		d->intobj = NULL;
		d->isr = NULL;
		return -5;	/* -EIO */
	}
	return 0;
}

static void axb_irq_disconnect(void *ctx)
{
	struct axb_dev *d = ctx;

	if (d->intobj) {
		IoDisconnectInterrupt(d->intobj);
		d->intobj = NULL;
	}
	d->isr = NULL;
}

struct axb_sync_arg {
	lkpi_os_cb fn;
	void *arg;
};

static BOOLEAN NTAPI axb_sync_cb(PVOID ctx)
{
	struct axb_sync_arg *s = ctx;

	s->fn(s->arg);
	return TRUE;
}

static void axb_irq_sync(void *ctx, lkpi_os_cb fn, void *arg)
{
	struct axb_dev *d = ctx;
	struct axb_sync_arg s = { fn, arg };

	if (d->intobj)
		KeSynchronizeExecution(d->intobj, axb_sync_cb, &s);
	else
		fn(arg);
}

/* ------------------------------------------------------------------ */
/* PnP helpers                                                         */

static NTSTATUS NTAPI axb_sync_complete(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx)
{
	(void)dev;
	if (irp->PendingReturned)
		KeSetEvent((PKEVENT)ctx, IO_NO_INCREMENT, FALSE);
	return STATUS_MORE_PROCESSING_REQUIRED;
}

/* send irp down and wait for completion; caller completes it */
static NTSTATUS axb_forward_sync(struct axb_dev *d, PIRP irp)
{
	KEVENT ev;
	NTSTATUS st;

	KeInitializeEvent(&ev, NotificationEvent, FALSE);
	IoCopyCurrentIrpStackLocationToNext(irp);
	IoSetCompletionRoutine(irp, axb_sync_complete, &ev, TRUE, TRUE, TRUE);
	st = IoCallDriver(d->lower, irp);
	if (st == STATUS_PENDING) {
		KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
		st = irp->IoStatus.Status;
	}
	return st;
}

static NTSTATUS axb_get_bus_interface(struct axb_dev *d)
{
	KEVENT ev;
	IO_STATUS_BLOCK iosb;
	PIRP irp;
	PIO_STACK_LOCATION sp;
	PDEVICE_OBJECT top;
	NTSTATUS st;

	top = IoGetAttachedDeviceReference(d->self);
	KeInitializeEvent(&ev, NotificationEvent, FALSE);
	irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, top, NULL, 0, NULL, &ev, &iosb);
	if (!irp) {
		ObDereferenceObject(top);
		return STATUS_INSUFFICIENT_RESOURCES;
	}
	irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
	sp = IoGetNextIrpStackLocation(irp);
	sp->MinorFunction = IRP_MN_QUERY_INTERFACE;
	sp->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
	sp->Parameters.QueryInterface.Size = sizeof(BUS_INTERFACE_STANDARD);
	sp->Parameters.QueryInterface.Version = 1;
	sp->Parameters.QueryInterface.Interface = (PINTERFACE)&d->bus;
	sp->Parameters.QueryInterface.InterfaceSpecificData = NULL;
	st = IoCallDriver(top, irp);
	if (st == STATUS_PENDING) {
		KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
		st = iosb.Status;
	}
	ObDereferenceObject(top);
	if (NT_SUCCESS(st))
		d->have_bus = TRUE;
	return st;
}

static void axb_put_bus_interface(struct axb_dev *d)
{
	if (d->have_bus) {
		d->bus.InterfaceDereference(d->bus.Context);
		d->have_bus = FALSE;
	}
}

/* Which BAR does a raw memory resource belong to? Match against config. */
static int axb_bar_index(struct axb_dev *d, ULONGLONG raw_start)
{
	int i;

	for (i = 0; i < 6; i++) {
		ULONG bar = 0, hi = 0;
		ULONGLONG base;

		if (axb_cfg_read(d, 0x10 + i * 4, &bar, 4) != 4)
			continue;
		if (bar & 1)
			continue;		/* I/O BAR */
		base = bar & ~0xfULL;
		if ((bar & 0x6) == 0x4 && i < 5) {	/* 64-bit BAR */
			axb_cfg_read(d, 0x10 + (i + 1) * 4, &hi, 4);
			base |= (ULONGLONG)hi << 32;
		}
		if (base == raw_start)
			return i;
		if ((bar & 0x6) == 0x4)
			i++;
	}
	return -1;
}

static NTSTATUS axb_start(struct axb_dev *d, PIRP irp)
{
	PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
	PCM_RESOURCE_LIST raw = sp->Parameters.StartDevice.AllocatedResources;
	PCM_RESOURCE_LIST trans = sp->Parameters.StartDevice.AllocatedResourcesTranslated;
	struct lkpi_os_pci_glue glue;
	ULONG i, bus = 0, devfn = 0, len;
	NTSTATUS st;

	if (!raw || !trans || !raw->Count || !trans->Count)
		return STATUS_DEVICE_CONFIGURATION_ERROR;
	st = axb_get_bus_interface(d);
	if (!NT_SUCCESS(st)) {
		axb_log("axwin: no PCI bus interface (0x%08lx)\n", st, 0);
		return st;
	}

	RtlZeroMemory(&glue, sizeof(glue));
	for (i = 0; i < trans->List[0].PartialResourceList.Count && i < raw->List[0].PartialResourceList.Count; i++) {
		PCM_PARTIAL_RESOURCE_DESCRIPTOR t = &trans->List[0].PartialResourceList.PartialDescriptors[i];
		PCM_PARTIAL_RESOURCE_DESCRIPTOR r = &raw->List[0].PartialResourceList.PartialDescriptors[i];

		switch (t->Type) {
		case CmResourceTypeMemory: {
			int bar = axb_bar_index(d, (ULONGLONG)r->u.Memory.Start.QuadPart);

			if (bar < 0) {
				axb_log("axwin: memory resource %lx matches no BAR\n",
					(ULONG_PTR)r->u.Memory.Start.LowPart, 0);
				break;
			}
			glue.bar[bar].phys = (lkpi_os_u64)t->u.Memory.Start.QuadPart;
			glue.bar[bar].len = t->u.Memory.Length;
			glue.bar[bar].is_mem = 1;
			break;
		}
		case CmResourceTypeInterrupt:
			d->int_vector = t->u.Interrupt.Vector;
			d->int_irql = (KIRQL)t->u.Interrupt.Level;
			d->int_affinity = t->u.Interrupt.Affinity;
			d->int_mode = (t->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive;
			d->int_shared = t->ShareDisposition == CmResourceShareShared;
			d->have_int = TRUE;
			glue.irq_vector = r->u.Interrupt.Vector ? r->u.Interrupt.Vector : 1;
			break;
		default:
			break;
		}
	}

	/* location: DevicePropertyBusNumber / DevicePropertyAddress */
	IoGetDeviceProperty(d->pdo, DevicePropertyBusNumber, sizeof(bus), &bus, &len);
	if (NT_SUCCESS(IoGetDeviceProperty(d->pdo, DevicePropertyAddress, sizeof(devfn), &devfn, &len)))
		devfn = ((devfn >> 16) << 3) | (devfn & 0xffff);	/* (dev << 16 | func) -> devfn */

	glue.ctx = d;
	glue.bus = bus;
	glue.devfn = devfn;
	glue.irq_msi_capable = 0;
	glue.cfg_read = axb_cfg_read;
	glue.cfg_write = axb_cfg_write;
	glue.irq_connect = axb_irq_connect;
	glue.irq_disconnect = axb_irq_disconnect;
	glue.irq_sync = axb_irq_sync;
	glue.os_device = d->self;

	d->pdev = lkpi_pci_attach(&glue);
	if (!d->pdev) {
		axb_put_bus_interface(d);
		return STATUS_DEVICE_CONFIGURATION_ERROR;
	}
	d->started = TRUE;
	return STATUS_SUCCESS;
}

static void axb_stop(struct axb_dev *d)
{
	if (d->started) {
		lkpi_pci_detach(d->pdev);
		d->pdev = NULL;
		d->started = FALSE;
	}
	axb_irq_disconnect(d);
	axb_put_bus_interface(d);
	d->have_int = FALSE;
}

/* ------------------------------------------------------------------ */
/* dispatch                                                            */

static NTSTATUS NTAPI axb_pnp(PDEVICE_OBJECT dev, PIRP irp)
{
	struct axb_dev *d = dev->DeviceExtension;
	PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
	NTSTATUS st;

	switch (sp->MinorFunction) {
	case IRP_MN_START_DEVICE:
		st = axb_forward_sync(d, irp);
		if (NT_SUCCESS(st))
			st = axb_start(d, irp);
		irp->IoStatus.Status = st;
		IoCompleteRequest(irp, IO_NO_INCREMENT);
		return st;

	case IRP_MN_STOP_DEVICE:
	case IRP_MN_SURPRISE_REMOVAL:
		axb_stop(d);
		irp->IoStatus.Status = STATUS_SUCCESS;
		break;

	case IRP_MN_QUERY_STOP_DEVICE:
	case IRP_MN_QUERY_REMOVE_DEVICE:
	case IRP_MN_CANCEL_STOP_DEVICE:
	case IRP_MN_CANCEL_REMOVE_DEVICE:
		irp->IoStatus.Status = STATUS_SUCCESS;
		break;

	case IRP_MN_REMOVE_DEVICE:
		axb_stop(d);
		irp->IoStatus.Status = STATUS_SUCCESS;
		IoSkipCurrentIrpStackLocation(irp);
		st = IoCallDriver(d->lower, irp);
		IoDetachDevice(d->lower);
		IoDeleteDevice(dev);
		return st;

	default:
		break;
	}
	IoSkipCurrentIrpStackLocation(irp);
	return IoCallDriver(d->lower, irp);
}

static NTSTATUS NTAPI axb_power(PDEVICE_OBJECT dev, PIRP irp)
{
	struct axb_dev *d = dev->DeviceExtension;

	PoStartNextPowerIrp(irp);
	IoSkipCurrentIrpStackLocation(irp);
	return PoCallDriver(d->lower, irp);
}

static NTSTATUS NTAPI axb_passthru(PDEVICE_OBJECT dev, PIRP irp)
{
	struct axb_dev *d = dev->DeviceExtension;

	IoSkipCurrentIrpStackLocation(irp);
	return IoCallDriver(d->lower, irp);
}

static NTSTATUS NTAPI axb_add_device(PDRIVER_OBJECT drv, PDEVICE_OBJECT pdo)
{
	PDEVICE_OBJECT fdo;
	struct axb_dev *d;
	NTSTATUS st;

	if (!axb_lkpi_ok)
		return STATUS_DEVICE_CONFIGURATION_ERROR;
	st = IoCreateDevice(drv, sizeof(*d), NULL, FILE_DEVICE_NETWORK, FILE_DEVICE_SECURE_OPEN,
			    FALSE, &fdo);
	if (!NT_SUCCESS(st))
		return st;
	d = fdo->DeviceExtension;
	RtlZeroMemory(d, sizeof(*d));
	d->self = fdo;
	d->pdo = pdo;
	d->lower = IoAttachDeviceToDeviceStack(fdo, pdo);
	if (!d->lower) {
		IoDeleteDevice(fdo);
		return STATUS_NO_SUCH_DEVICE;
	}
	fdo->Flags &= ~DO_DEVICE_INITIALIZING;
	return STATUS_SUCCESS;
}

static VOID NTAPI axb_unload(PDRIVER_OBJECT drv)
{
	(void)drv;
	if (axb_lkpi_ok)
		lkpi_exit();
	axb_lkpi_ok = 0;
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING reg)
{
	int i, ret;

	(void)reg;
	for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
		drv->MajorFunction[i] = axb_passthru;
	drv->MajorFunction[IRP_MJ_PNP] = axb_pnp;
	drv->MajorFunction[IRP_MJ_POWER] = axb_power;
	drv->DriverExtension->AddDevice = axb_add_device;
	drv->DriverUnload = axb_unload;

	ret = lkpi_init();
	if (ret) {
		axb_log("axwin: lkpi_init failed: %d\n", (ULONG_PTR)ret, 0);
		return STATUS_UNSUCCESSFUL;
	}
	axb_lkpi_ok = 1;
	return STATUS_SUCCESS;
}
