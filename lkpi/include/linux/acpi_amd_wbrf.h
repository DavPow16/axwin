/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_ACPI_AMD_WBRF_H
#define LKPI_LINUX_ACPI_AMD_WBRF_H

#include <linux/device.h>
struct wbrf_ranges_in_out;
static inline bool acpi_amd_wbrf_supported_producer(struct device *dev) { (void)dev; return false; }
static inline int acpi_amd_wbrf_add_remove(struct device *dev, uint8_t action, struct wbrf_ranges_in_out *in) { (void)dev; (void)action; (void)in; return -19; }
#define WBRF_RECORD_ADD 0
#define WBRF_RECORD_REMOVE 1
#define MAX_NUM_OF_WBRF_RANGES 11
struct freq_band_range { u64 start; u64 end; };
struct wbrf_ranges_in_out { u64 num_of_ranges; struct freq_band_range band_list[MAX_NUM_OF_WBRF_RANGES]; };

#endif
