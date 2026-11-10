/*
 * Toolchain smoke test: the smallest possible WDM driver.
 * Proves that mingw-w64 GCC can produce a 32-bit .sys that loads on
 * Windows XP and later. Not part of the real driver.
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <ntddk.h>

static void NTAPI HelloUnload(PDRIVER_OBJECT DriverObject)
{
	UNREFERENCED_PARAMETER(DriverObject);
	DbgPrint("axwin-hello: unload\n");
}

/* Exercise 64-bit division so the libgcc helpers get linked and checked. */
static volatile ULONGLONG hello_num = 0x123456789ULL;
static volatile ULONG hello_den = 7;

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject,
			   PUNICODE_STRING RegistryPath)
{
	ULONGLONG q = hello_num / hello_den;

	UNREFERENCED_PARAMETER(RegistryPath);
	DriverObject->DriverUnload = HelloUnload;
	DbgPrint("axwin-hello: loaded, 0x123456789/7 = %I64u\n", q);
	return STATUS_SUCCESS;
}
