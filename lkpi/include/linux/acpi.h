/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_ACPI_H
#define LKPI_LINUX_ACPI_H

#include <linux/types.h>
#include <linux/uuid.h>
/* ACPI is not wired up: no handles, all evaluations fail. */
typedef void *acpi_handle;
typedef u32 acpi_status;
typedef u64 acpi_size;
typedef char *acpi_string;
#define AE_OK 0
#define AE_NOT_FOUND 5
#define ACPI_FAILURE(s) ((s) != AE_OK)
#define ACPI_SUCCESS(s) ((s) == AE_OK)
#define ACPI_HANDLE(dev) ((acpi_handle)NULL)
#define ACPI_TYPE_INTEGER 1
#define ACPI_TYPE_STRING 2
#define ACPI_TYPE_BUFFER 3
#define ACPI_TYPE_PACKAGE 4
#define ACPI_ALLOCATE_BUFFER ((acpi_size)-1)
union acpi_object {
	u32 type;
	struct { u32 type; u64 value; } integer;
	struct { u32 type; u32 length; char *pointer; } string;
	struct { u32 type; u32 length; u8 *pointer; } buffer;
	struct { u32 type; u32 count; union acpi_object *elements; } package;
};
struct acpi_buffer { acpi_size length; void *pointer; };
struct acpi_object_list { u32 count; union acpi_object *pointer; };
static inline acpi_status acpi_evaluate_object(acpi_handle h, acpi_string p, struct acpi_object_list *l, struct acpi_buffer *b)
{ (void)h; (void)p; (void)l; (void)b; return AE_NOT_FOUND; }
static inline union acpi_object *acpi_evaluate_dsm(acpi_handle h, const guid_t *g, u64 r, u64 f, union acpi_object *a)
{ (void)h; (void)g; (void)r; (void)f; (void)a; return NULL; }
static inline bool acpi_check_dsm(acpi_handle h, const guid_t *g, u64 r, u64 f) { (void)h; (void)g; (void)r; (void)f; return false; }
static inline acpi_status acpi_get_handle(acpi_handle p, const char *n, acpi_handle *r) { (void)p; (void)n; (void)r; return AE_NOT_FOUND; }
#define ACPI_FREE(p) kfree(p)

#endif
