/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_FIRMWARE_H
#define LKPI_LINUX_FIRMWARE_H

#include <linux/types.h>
#include <linux/module.h>
#include <linux/gfp_types.h>
struct device;
struct module;
struct firmware {
	size_t size;
	const u8 *data;
	void *priv;
};
/* Files are read from %SystemRoot%\System32\drivers\<lkpi fw dir>\ */
int request_firmware(const struct firmware **fw, const char *name, struct device *device);
int firmware_request_nowarn(const struct firmware **fw, const char *name, struct device *device);
int request_firmware_direct(const struct firmware **fw, const char *name, struct device *device);
int request_firmware_nowait(struct module *module, bool uevent, const char *name, struct device *device,
			    gfp_t gfp, void *context, void (*cont)(const struct firmware *fw, void *context));
void release_firmware(const struct firmware *fw);
#define FW_ACTION_NOUEVENT 0
#define FW_ACTION_UEVENT 1

#endif
