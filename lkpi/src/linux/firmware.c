/*
 * Firmware loading from %SystemRoot%\System32\drivers\axwin\ and device
 * coredumps written to the same directory.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/firmware.h>
#include <linux/devcoredump.h>
#include <linux/device.h>
#include <linux/workqueue.h>
#include <linux/slab.h>
#include <linux/errno.h>
#include <lkpi/os.h>

static int lkpi_fw_load(const struct firmware **fw_p, const char *name, struct device *dev, bool warn)
{
	struct firmware *fw;
	void *data;
	lkpi_os_size_t len;
	int ret;

	*fw_p = NULL;
	if (lkpi_in_atomic())
		return -EAGAIN;
	fw = kzalloc(sizeof(*fw), GFP_KERNEL);
	if (!fw)
		return -ENOMEM;
	ret = lkpi_os_read_firmware(name, &data, &len);
	if (ret) {
		if (warn)
			dev_warn(dev, "firmware: failed to load %s (%d)\n", name, ret);
		kfree(fw);
		return ret;
	}
	fw->data = data;
	fw->size = len;
	fw->priv = data;
	dev_info(dev, "firmware: loaded %s (%zu bytes)\n", name, fw->size);
	*fw_p = fw;
	return 0;
}

int request_firmware(const struct firmware **fw, const char *name, struct device *device)
{
	return lkpi_fw_load(fw, name, device, true);
}

int firmware_request_nowarn(const struct firmware **fw, const char *name, struct device *device)
{
	return lkpi_fw_load(fw, name, device, false);
}

int request_firmware_direct(const struct firmware **fw, const char *name, struct device *device)
{
	return lkpi_fw_load(fw, name, device, false);
}

void release_firmware(const struct firmware *fw)
{
	if (!fw)
		return;
	lkpi_os_pool_free(fw->priv);
	kfree(fw);
}

struct lkpi_fw_async {
	struct work_struct work;
	char *name;
	struct device *dev;
	void *context;
	bool uevent;
	void (*cont)(const struct firmware *fw, void *context);
};

static void lkpi_fw_async_work(struct work_struct *w)
{
	struct lkpi_fw_async *a = container_of(w, struct lkpi_fw_async, work);
	const struct firmware *fw;

	lkpi_fw_load(&fw, a->name, a->dev, a->uevent);
	a->cont(fw, a->context);
	kfree(a->name);
	kfree(a);
}

int request_firmware_nowait(struct module *module, bool uevent, const char *name, struct device *device,
			    gfp_t gfp, void *context, void (*cont)(const struct firmware *fw, void *context))
{
	struct lkpi_fw_async *a = kzalloc(sizeof(*a), gfp);

	(void)module;
	if (!a)
		return -ENOMEM;
	a->name = kstrdup(name, gfp);
	if (!a->name) {
		kfree(a);
		return -ENOMEM;
	}
	a->dev = device;
	a->context = context;
	a->cont = cont;
	a->uevent = uevent;
	INIT_WORK(&a->work, lkpi_fw_async_work);
	schedule_work(&a->work);
	return 0;
}

/* ---- coredumps ---- */

struct lkpi_dump {
	struct work_struct work;
	void *data;
	size_t len;
	char name[48];
};

static atomic_t lkpi_dump_seq = ATOMIC_INIT(0);

static void lkpi_dump_work(struct work_struct *w)
{
	struct lkpi_dump *d = container_of(w, struct lkpi_dump, work);
	int ret = lkpi_os_write_dump(d->name, d->data, d->len);

	if (ret)
		pr_warn("could not write %s (%d)\n", d->name, ret);
	else
		pr_info("wrote firmware dump %s (%zu bytes)\n", d->name, d->len);
	vfree(d->data);
	kfree(d);
}

void dev_coredumpv(struct device *dev, void *data, size_t datalen, gfp_t gfp)
{
	struct lkpi_dump *d = kzalloc(sizeof(*d), gfp);

	(void)dev;
	if (!d) {
		vfree(data);
		return;
	}
	d->data = data;
	d->len = datalen;
	snprintf(d->name, sizeof(d->name), "dump-%u.bin", atomic_inc_return(&lkpi_dump_seq) % 8);
	INIT_WORK(&d->work, lkpi_dump_work);
	schedule_work(&d->work);
}

void dev_coredumpsg(struct device *dev, struct scatterlist *table, size_t datalen, gfp_t gfp)
{
	void *buf = kmalloc(datalen, gfp | __GFP_NOWARN);

	if (buf) {
		sg_copy_to_buffer(table, sg_nents(table), buf, datalen);
		dev_coredumpv(dev, buf, datalen, gfp);
	} else {
		dev_warn(dev, "dropping %zu byte firmware dump (no memory)\n", datalen);
	}
	_devcd_free_sgtable(table);
}
