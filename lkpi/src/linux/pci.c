/*
 * PCI core: driver registry, probe/remove driven by the front end, and
 * config space / BAR / interrupt helpers on top of struct
 * lkpi_os_pci_glue.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/kernel.h>
#include <linux/pci.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/workqueue.h>
#include <linux/errno.h>
#include "internal.h"

static DEFINE_MUTEX(lkpi_pci_mutex);
static LIST_HEAD(lkpi_pci_drivers_list);
static LIST_HEAD(lkpi_pci_devices);
static DEFINE_SPINLOCK(lkpi_pci_dev_lock);

struct lkpi_pci_drv {
	struct list_head list;
	struct pci_driver *drv;
};

/* ---- config space ---- */

static int lkpi_cfg_read(const struct pci_dev *dev, int where, void *val, unsigned int len)
{
	struct lkpi_pci_dev *lp = to_lkpi_pci((struct pci_dev *)dev);

	if (!lp->glue.cfg_read || lp->glue.cfg_read(lp->glue.ctx, where, val, len) != (int)len) {
		memset(val, 0xff, len);
		return PCIBIOS_DEVICE_NOT_FOUND;
	}
	return PCIBIOS_SUCCESSFUL;
}

static int lkpi_cfg_write(const struct pci_dev *dev, int where, const void *val, unsigned int len)
{
	struct lkpi_pci_dev *lp = to_lkpi_pci((struct pci_dev *)dev);

	if (!lp->glue.cfg_write || lp->glue.cfg_write(lp->glue.ctx, where, val, len) != (int)len)
		return PCIBIOS_DEVICE_NOT_FOUND;
	return PCIBIOS_SUCCESSFUL;
}

int pci_read_config_byte(const struct pci_dev *dev, int where, u8 *val)
{ return lkpi_cfg_read(dev, where, val, 1); }
int pci_read_config_word(const struct pci_dev *dev, int where, u16 *val)
{ return lkpi_cfg_read(dev, where, val, 2); }
int pci_read_config_dword(const struct pci_dev *dev, int where, u32 *val)
{ return lkpi_cfg_read(dev, where, val, 4); }
int pci_write_config_byte(const struct pci_dev *dev, int where, u8 val)
{ return lkpi_cfg_write(dev, where, &val, 1); }
int pci_write_config_word(const struct pci_dev *dev, int where, u16 val)
{ return lkpi_cfg_write(dev, where, &val, 2); }
int pci_write_config_dword(const struct pci_dev *dev, int where, u32 val)
{ return lkpi_cfg_write(dev, where, &val, 4); }

u8 pci_find_capability(struct pci_dev *dev, int cap)
{
	u8 pos, id;
	u16 status;
	int ttl = 48;

	if (pci_read_config_word(dev, PCI_STATUS, &status) || !(status & PCI_STATUS_CAP_LIST))
		return 0;
	if (pci_read_config_byte(dev, PCI_CAPABILITY_LIST, &pos))
		return 0;
	while (ttl-- && pos >= 0x40) {
		pos &= ~3;
		if (pci_read_config_byte(dev, pos + PCI_CAP_LIST_ID, &id))
			return 0;
		if (id == 0xff)
			return 0;
		if (id == cap)
			return pos;
		if (pci_read_config_byte(dev, pos + PCI_CAP_LIST_NEXT, &pos))
			return 0;
	}
	return 0;
}

/* Extended config space is only reachable where the OS exposes it
 * (Vista+ with MMCONFIG); on XP this finds nothing. */
u16 pci_find_ext_capability(struct pci_dev *dev, int cap)
{
	u32 header;
	int ttl = (4096 - 256) / 8;
	int pos = 0x100;

	if (!pci_is_pcie(dev))
		return 0;
	if (pci_read_config_dword(dev, pos, &header) || header == 0 || header == 0xffffffff)
		return 0;
	while (ttl-- > 0) {
		if (PCI_EXT_CAP_ID(header) == cap && pos != 0)
			return pos;
		pos = PCI_EXT_CAP_NEXT(header);
		if (pos < 0x100)
			break;
		if (pci_read_config_dword(dev, pos, &header))
			break;
	}
	return 0;
}

int pcie_capability_read_word(struct pci_dev *dev, int pos, u16 *val)
{
	*val = 0;
	if (!pci_is_pcie(dev))
		return -EINVAL;
	return pci_read_config_word(dev, dev->pcie_cap + pos, val) ? -EIO : 0;
}

int pcie_capability_read_dword(struct pci_dev *dev, int pos, u32 *val)
{
	*val = 0;
	if (!pci_is_pcie(dev))
		return -EINVAL;
	return pci_read_config_dword(dev, dev->pcie_cap + pos, val) ? -EIO : 0;
}

int pcie_capability_write_word(struct pci_dev *dev, int pos, u16 val)
{
	if (!pci_is_pcie(dev))
		return -EINVAL;
	return pci_write_config_word(dev, dev->pcie_cap + pos, val) ? -EIO : 0;
}

int pcie_capability_clear_and_set_word(struct pci_dev *dev, int pos, u16 clear, u16 set)
{
	u16 v;
	int r = pcie_capability_read_word(dev, pos, &v);

	if (r)
		return r;
	return pcie_capability_write_word(dev, pos, (v & ~clear) | set);
}

/* ---- enable / resources ---- */

static int lkpi_cmd_set(struct pci_dev *dev, u16 set, u16 clear)
{
	u16 cmd;

	if (pci_read_config_word(dev, PCI_COMMAND, &cmd))
		return -EIO;
	if (((cmd | set) & ~clear) != cmd)
		pci_write_config_word(dev, PCI_COMMAND, (cmd | set) & ~clear);
	return 0;
}

int pci_enable_device(struct pci_dev *dev)
{
	return lkpi_cmd_set(dev, PCI_COMMAND_MEMORY, 0);
}

int pcim_enable_device(struct pci_dev *dev)
{
	return pci_enable_device(dev);
}

void pci_disable_device(struct pci_dev *dev)
{
	lkpi_cmd_set(dev, 0, PCI_COMMAND_MASTER);
}

void pci_set_master(struct pci_dev *dev)
{
	lkpi_cmd_set(dev, PCI_COMMAND_MASTER, 0);
}

void pci_clear_master(struct pci_dev *dev)
{
	lkpi_cmd_set(dev, 0, PCI_COMMAND_MASTER);
}

int pcim_request_all_regions(struct pci_dev *dev, const char *name)
{
	(void)dev; (void)name;
	return 0;	/* the OS has already assigned the resources to us */
}

void __iomem *pci_iomap(struct pci_dev *dev, int bar, unsigned long maxlen)
{
	resource_size_t len = pci_resource_len(dev, bar);

	if (bar < 0 || bar >= PCI_NUM_RESOURCES || !len)
		return NULL;
	if (dev->iomap[bar])
		return dev->iomap[bar];
	if (maxlen && maxlen < len)
		len = maxlen;
	dev->iomap[bar] = lkpi_os_map_io(pci_resource_start(dev, bar), len);
	return dev->iomap[bar];
}

void __iomem *pcim_iomap(struct pci_dev *dev, int bar, unsigned long maxlen)
{
	return pci_iomap(dev, bar, maxlen);	/* unmapped in lkpi_pci_detach */
}

void pci_iounmap(struct pci_dev *dev, void __iomem *addr)
{
	int i;

	for (i = 0; i < PCI_NUM_RESOURCES; i++)
		if (dev->iomap[i] == addr) {
			lkpi_os_unmap_io(addr, pci_resource_len(dev, i));
			dev->iomap[i] = NULL;
		}
}

int pci_assign_resource(struct pci_dev *dev, int i)
{
	(void)dev; (void)i;
	return 0;
}

/* ---- interrupts ---- */

int pci_enable_msi(struct pci_dev *dev)
{
	if (!to_lkpi_pci(dev)->glue.irq_msi_capable)
		return -ENOTSUPP;
	dev->msi_enabled = 1;
	return 0;
}

void pci_disable_msi(struct pci_dev *dev)
{
	dev->msi_enabled = 0;
}

int pci_enable_msix_range(struct pci_dev *dev, struct msix_entry *entries, int minvec, int maxvec)
{
	(void)dev; (void)entries; (void)minvec; (void)maxvec;
	return -ENOTSUPP;	/* MSI-X is not wired up (and absent on XP) */
}

void pci_disable_msix(struct pci_dev *dev)
{
	dev->msix_enabled = 0;
}

int pci_alloc_irq_vectors(struct pci_dev *dev, unsigned int min_vecs, unsigned int max_vecs,
			  unsigned int flags)
{
	(void)max_vecs;
	if (min_vecs > 1)
		return -ENOSPC;
	if ((flags & PCI_IRQ_MSI) && pci_enable_msi(dev) == 0)
		return 1;
	if (flags & PCI_IRQ_INTX)
		return 1;
	return -ENOTSUPP;
}

void pci_free_irq_vectors(struct pci_dev *dev)
{
	pci_disable_msi(dev);
}

int pci_irq_vector(struct pci_dev *dev, unsigned int nr)
{
	return nr == 0 ? (int)dev->irq : -EINVAL;
}

struct lkpi_pci_dev *lkpi_pci_find_irq(unsigned int irq)
{
	struct lkpi_pci_dev *lp, *found = NULL;

	spin_lock(&lkpi_pci_dev_lock);
	list_for_each_entry(lp, &lkpi_pci_devices, list)
		if (lp->pdev.irq == irq) {
			found = lp;
			break;
		}
	spin_unlock(&lkpi_pci_dev_lock);
	return found;
}

/* ---- power / link / reset ---- */

int pci_disable_link_state(struct pci_dev *pdev, int state)
{
	u16 clear = 0;

	if (state & PCIE_LINK_STATE_L0S)
		clear |= PCI_EXP_LNKCTL_ASPM_L0S;
	if (state & PCIE_LINK_STATE_L1)
		clear |= PCI_EXP_LNKCTL_ASPM_L1;
	if (state & PCIE_LINK_STATE_CLKPM)
		clear |= PCI_EXP_LNKCTL_CLKREQ_EN;
	return pcie_capability_clear_and_set_word(pdev, PCI_EXP_LNKCTL, clear, 0);
}

/*
 * Card recovery. A card that resets itself (PCIe link drop, power
 * glitch) comes back with memory decoding off and its BARs cleared, and
 * only Windows' PCI driver would set them up again (at the next boot).
 * Keep the header as Windows configured it and write it back.
 */
static void lkpi_pci_save_config(struct lkpi_pci_dev *lp)
{
	struct pci_dev *pdev = &lp->pdev;
	int i;

	for (i = 0; i < 16; i++)
		pci_read_config_dword(pdev, i * 4, &lp->saved_cfg[i]);
	if (pdev->pcie_cap) {
		pcie_capability_read_word(pdev, PCI_EXP_DEVCTL, &lp->saved_exp[0]);
		pcie_capability_read_word(pdev, PCI_EXP_LNKCTL, &lp->saved_exp[1]);
		pcie_capability_read_word(pdev, PCI_EXP_DEVCTL2, &lp->saved_exp[2]);
	}
}

static int lkpi_pci_restore_config(struct lkpi_pci_dev *lp)
{
	struct pci_dev *pdev = &lp->pdev;
	u32 id, v;
	u16 cmd;
	int i;

	pci_read_config_dword(pdev, PCI_VENDOR_ID, &id);
	if (id != lp->saved_cfg[0]) {
		pci_err(pdev, "card not answering on the bus (id %08x)\n", id);
		return -ENODEV;
	}
	pci_read_config_word(pdev, PCI_COMMAND, &cmd);
	pci_read_config_dword(pdev, PCI_BASE_ADDRESS_0, &v);
	pci_info(pdev, "restoring PCI config (command %04x, BAR0 %08x; set up: %04x, %08x)\n",
		 cmd, v, lp->saved_cfg[1] & 0xffff, lp->saved_cfg[4]);
	pci_write_config_word(pdev, PCI_COMMAND, 0);
	for (i = PCI_BASE_ADDRESS_0; i <= PCI_BASE_ADDRESS_5; i += 4)
		pci_write_config_dword(pdev, i, lp->saved_cfg[i / 4]);
	pci_write_config_dword(pdev, PCI_ROM_ADDRESS, lp->saved_cfg[PCI_ROM_ADDRESS / 4]);
	pci_write_config_byte(pdev, PCI_CACHE_LINE_SIZE, lp->saved_cfg[3] & 0xff);
	pci_write_config_byte(pdev, PCI_LATENCY_TIMER, (lp->saved_cfg[3] >> 8) & 0xff);
	pci_write_config_byte(pdev, PCI_INTERRUPT_LINE, lp->saved_cfg[15] & 0xff);
	if (pdev->pcie_cap) {
		pcie_capability_write_word(pdev, PCI_EXP_DEVCTL, lp->saved_exp[0]);
		pcie_capability_write_word(pdev, PCI_EXP_LNKCTL, lp->saved_exp[1]);
		pcie_capability_write_word(pdev, PCI_EXP_DEVCTL2, lp->saved_exp[2]);
		pcie_capability_write_word(pdev, PCI_EXP_DEVSTA, 0x000f);	/* clear errors */
	}
	pci_write_config_word(pdev, PCI_STATUS, 0xffff);			/* clear errors */
	pci_write_config_word(pdev, PCI_COMMAND, lp->saved_cfg[1] & 0xffff);
	return 0;
}

int pci_reset_function(struct pci_dev *dev)
{
	pci_warn(dev, "function reset not supported\n");
	return -ENOTTY;
}

static int lkpi_queue_reprobe(struct device *dev, bool release_only, bool restore);

/*
 * The driver found its device inaccessible (iwlwifi with remove_when_gone,
 * on CSR reads of 0xffffffff): rebuild it in place, the Windows adapter
 * staying up. A few times; a card that keeps falling off stays down.
 */
void pci_stop_and_remove_bus_device(struct pci_dev *dev)
{
	struct lkpi_pci_dev *lp = to_lkpi_pci(dev);
	int i, slot = -1, recent = 0;

	/* 0 is an empty slot (never compared as a time: jiffies is the
	 * Windows tick count, which can be past half its range) */
	for (i = 0; i < ARRAY_SIZE(lp->recovered); i++) {
		if (lp->recovered[i] && time_before(jiffies, lp->recovered[i] + 10 * 60 * HZ))
			recent++;
		else if (slot < 0)
			slot = i;
	}
	if (slot < 0) {
		pci_err(dev, "card lost %d times in 10 minutes; giving up - disable and enable the adapter to retry\n",
			recent + 1);
		lkpi_queue_reprobe(&dev->dev, true, false);
		return;
	}
	lp->recovered[slot] = jiffies | 1;
	pci_warn(dev, "card inaccessible; resetting it (%d in the last 10 minutes)\n", recent + 1);
	lkpi_queue_reprobe(&dev->dev, false, true);
}

unsigned int pci_rescan_bus(struct pci_bus *bus)
{
	(void)bus;
	return 0;
}

static DEFINE_MUTEX(lkpi_rescan_mutex);

void pci_lock_rescan_remove(void)
{
	mutex_lock(&lkpi_rescan_mutex);
}

void pci_unlock_rescan_remove(void)
{
	mutex_unlock(&lkpi_rescan_mutex);
}

/* ---- device lookup ---- */

struct pci_dev *pci_get_device(unsigned int vendor, unsigned int device, struct pci_dev *from)
{
	struct lkpi_pci_dev *lp;
	bool past = !from;
	struct pci_dev *found = NULL;

	spin_lock(&lkpi_pci_dev_lock);
	list_for_each_entry(lp, &lkpi_pci_devices, list) {
		if (!past) {
			past = &lp->pdev == from;
			continue;
		}
		if ((vendor == (unsigned int)PCI_ANY_ID || lp->pdev.vendor == vendor) &&
		    (device == (unsigned int)PCI_ANY_ID || lp->pdev.device == device)) {
			found = &lp->pdev;
			break;
		}
	}
	spin_unlock(&lkpi_pci_dev_lock);
	return found;
}

struct pci_dev *pci_get_slot(struct pci_bus *bus, unsigned int devfn)
{
	struct lkpi_pci_dev *lp;
	struct pci_dev *found = NULL;

	spin_lock(&lkpi_pci_dev_lock);
	list_for_each_entry(lp, &lkpi_pci_devices, list)
		if (lp->pdev.bus->number == bus->number && lp->pdev.devfn == devfn) {
			found = &lp->pdev;
			break;
		}
	spin_unlock(&lkpi_pci_dev_lock);
	return found;
}

struct pci_dev *pci_get_domain_bus_and_slot(int domain, unsigned int busnr, unsigned int devfn)
{
	struct pci_bus b = { .number = busnr };

	(void)domain;
	return pci_get_slot(&b, devfn);
}

const struct pci_device_id *pci_match_id(const struct pci_device_id *ids, struct pci_dev *dev)
{
	if (!ids)
		return NULL;
	for (; ids->vendor || ids->subvendor || ids->class_mask; ids++) {
		if ((ids->vendor == PCI_ANY_ID || ids->vendor == dev->vendor) &&
		    (ids->device == PCI_ANY_ID || ids->device == dev->device) &&
		    (ids->subvendor == PCI_ANY_ID || ids->subvendor == dev->subsystem_vendor) &&
		    (ids->subdevice == PCI_ANY_ID || ids->subdevice == dev->subsystem_device) &&
		    !((ids->class ^ dev->class) & ids->class_mask))
			return ids;
	}
	return NULL;
}

/* ---- driver registry and binding ---- */

static int lkpi_pci_try_bind(struct lkpi_pci_dev *lp, struct pci_driver *drv)
{
	const struct pci_device_id *id = pci_match_id(drv->id_table, &lp->pdev);
	int ret;

	if (!id)
		return -ENODEV;
	lp->pdev.driver = drv;
	lp->pdev.dev.driver = &drv->driver;
	lp->drv = drv;
	ret = drv->probe(&lp->pdev, id);
	if (ret) {
		pci_err(&lp->pdev, "probe with driver %s failed: %d\n", drv->name, ret);
		lkpi_devres_release_all(&lp->pdev.dev);
		lp->pdev.driver = NULL;
		lp->pdev.dev.driver = NULL;
	}
	return ret;
}

int pci_register_driver(struct pci_driver *drv)
{
	struct lkpi_pci_drv *d = kzalloc(sizeof(*d), GFP_KERNEL);

	if (!d)
		return -ENOMEM;
	d->drv = drv;
	drv->driver.name = drv->name;
	mutex_lock(&lkpi_pci_mutex);
	list_add_tail(&d->list, &lkpi_pci_drivers_list);
	mutex_unlock(&lkpi_pci_mutex);
	return 0;
}

void pci_unregister_driver(struct pci_driver *drv)
{
	struct lkpi_pci_drv *d, *tmp;

	mutex_lock(&lkpi_pci_mutex);
	list_for_each_entry_safe(d, tmp, &lkpi_pci_drivers_list, list)
		if (d->drv == drv) {
			list_del(&d->list);
			kfree(d);
		}
	mutex_unlock(&lkpi_pci_mutex);
}

void *lkpi_pci_attach(const struct lkpi_os_pci_glue *glue)
{
	struct lkpi_pci_dev *lp;
	struct pci_dev *pdev;
	struct lkpi_pci_drv *d;
	u32 class_rev;
	int i;

	lp = kzalloc(sizeof(*lp), GFP_KERNEL);
	if (!lp)
		return NULL;
	lp->glue = *glue;
	pdev = &lp->pdev;
	lp->bus.number = glue->bus;
	pdev->bus = &lp->bus;
	pdev->devfn = glue->devfn;
	pdev->irq = glue->irq_vector;
	pdev->dma_mask = DMA_BIT_MASK(32);
	pdev->dev.dma_mask = &pdev->dma_mask;
	pdev->dev.coherent_dma_mask = DMA_BIT_MASK(32);
	pdev->dev.lkpi_os = glue->os_device;
	pdev->dev.bus = &pci_bus_type;
	INIT_LIST_HEAD(&pdev->dev.devres_head);
	spin_lock_init(&pdev->dev.devres_lock);
	snprintf(pdev->dev.lkpi_name, sizeof(pdev->dev.lkpi_name), "0000:%02x:%02x.%d",
		 glue->bus, PCI_SLOT(glue->devfn), PCI_FUNC(glue->devfn));
	for (i = 0; i < 6; i++) {
		pdev->resource_start[i] = glue->bar[i].phys;
		pdev->resource_len[i] = glue->bar[i].len;
	}
	pci_read_config_word(pdev, PCI_VENDOR_ID, &pdev->vendor);
	pci_read_config_word(pdev, PCI_DEVICE_ID, &pdev->device);
	pci_read_config_word(pdev, PCI_SUBSYSTEM_VENDOR_ID, &pdev->subsystem_vendor);
	pci_read_config_word(pdev, PCI_SUBSYSTEM_ID, &pdev->subsystem_device);
	pci_read_config_dword(pdev, PCI_CLASS_REVISION, &class_rev);
	pdev->revision = class_rev & 0xff;
	pdev->class = class_rev >> 8;
	pdev->pcie_cap = pci_find_capability(pdev, PCI_CAP_ID_EXP);
	if (pdev->pcie_cap) {
		u16 lnkctl;

		pcie_capability_read_word(pdev, PCI_EXP_LNKCTL, &lnkctl);
		pci_info(pdev, "PCIe link power saving: L0s %s, L1 %s, clock PM %s%s\n",
			 lnkctl & PCI_EXP_LNKCTL_ASPM_L0S ? "on" : "off",
			 lnkctl & PCI_EXP_LNKCTL_ASPM_L1 ? "on" : "off",
			 lnkctl & PCI_EXP_LNKCTL_CLKREQ_EN ? "on" : "off",
			 glue->no_link_pm ? " -> all off (adapter setting)" : "");
		if (glue->no_link_pm)
			pcie_capability_clear_word(pdev, PCI_EXP_LNKCTL,
						   PCI_EXP_LNKCTL_ASPMC | PCI_EXP_LNKCTL_CLKREQ_EN);
	}
	lkpi_pci_save_config(lp);

	pci_info(pdev, "[%04x:%04x] subsystem [%04x:%04x] rev %02x irq %u\n",
		 pdev->vendor, pdev->device, pdev->subsystem_vendor,
		 pdev->subsystem_device, pdev->revision, pdev->irq);

	spin_lock(&lkpi_pci_dev_lock);
	list_add_tail(&lp->list, &lkpi_pci_devices);
	spin_unlock(&lkpi_pci_dev_lock);

	mutex_lock(&lkpi_pci_mutex);
	list_for_each_entry(d, &lkpi_pci_drivers_list, list)
		if (lkpi_pci_try_bind(lp, d->drv) == 0)
			break;
	mutex_unlock(&lkpi_pci_mutex);

	if (!pdev->driver) {
		lkpi_pci_detach(pdev);
		return NULL;
	}
	return pdev;
}

static void lkpi_pci_unbind(struct pci_dev *pdev)
{
	if (pdev->driver && pdev->driver->remove)
		pdev->driver->remove(pdev);
	lkpi_devres_release_all(&pdev->dev);
	pdev->driver = NULL;
	pdev->dev.driver = NULL;
	pdev->dev.driver_data = NULL;
}

void lkpi_pci_detach(void *p)
{
	struct pci_dev *pdev = p;
	struct lkpi_pci_dev *lp;
	int i;

	if (!pdev)
		return;
	lp = to_lkpi_pci(pdev);
	mutex_lock(&lkpi_pci_mutex);
	lkpi_pci_unbind(pdev);
	mutex_unlock(&lkpi_pci_mutex);
	for (i = 0; i < PCI_NUM_RESOURCES; i++)
		if (pdev->iomap[i])
			pci_iounmap(pdev, pdev->iomap[i]);
	spin_lock(&lkpi_pci_dev_lock);
	list_del(&lp->list);
	spin_unlock(&lkpi_pci_dev_lock);
	kfree(lp);
}

/*
 * Standby. Unbinding is what the driver's remove path does on every
 * card; its suspend path expects Linux's system-sleep sequence
 * (mac80211/cfg80211 suspend first), which Windows does not drive.
 */
int lkpi_pci_power_down(void *p)
{
	struct pci_dev *pdev = p;

	flush_scheduled_work();		/* a queued reprobe first */
	pci_lock_rescan_remove();
	mutex_lock(&lkpi_pci_mutex);
	lkpi_pci_unbind(pdev);
	mutex_unlock(&lkpi_pci_mutex);
	pci_unlock_rescan_remove();
	return 0;
}

int lkpi_pci_power_up(void *p)
{
	struct pci_dev *pdev = p;
	struct lkpi_pci_dev *lp = to_lkpi_pci(pdev);
	int ret = -ENODEV;

	pci_lock_rescan_remove();
	mutex_lock(&lkpi_pci_mutex);
	if (!pdev->driver && lp->drv) {
		/* Windows restores the header on D0; writing it again is harmless */
		ret = lkpi_pci_restore_config(lp);
		if (!ret)
			ret = lkpi_pci_try_bind(lp, lp->drv);
	} else if (pdev->driver) {
		ret = 0;
	}
	mutex_unlock(&lkpi_pci_mutex);
	pci_unlock_rescan_remove();
	return ret;
}

/* ---- driver-requested rebind (firmware recovery) ---- */

struct lkpi_reprobe {
	struct work_struct work;
	struct pci_dev *pdev;
	bool release_only;
	bool restore;		/* rewrite the PCI config before binding */
};

static void lkpi_reprobe_work(struct work_struct *w)
{
	struct lkpi_reprobe *r = container_of(w, struct lkpi_reprobe, work);
	struct pci_dev *pdev = r->pdev;
	struct lkpi_pci_dev *lp = to_lkpi_pci(pdev);
	struct pci_driver *drv = lp->drv;

	pci_lock_rescan_remove();	/* after the requester's own removal work */
	mutex_lock(&lkpi_pci_mutex);
	lkpi_pci_unbind(pdev);
	if (!r->release_only && drv && (!r->restore || lkpi_pci_restore_config(lp) == 0)) {
		if (lkpi_pci_try_bind(lp, drv) == 0 && r->restore)
			pci_info(pdev, "card reset and back up\n");
	}
	mutex_unlock(&lkpi_pci_mutex);
	pci_unlock_rescan_remove();
	kfree(r);
}

static int lkpi_queue_reprobe(struct device *dev, bool release_only, bool restore)
{
	struct lkpi_reprobe *r = kzalloc(sizeof(*r), GFP_ATOMIC);

	if (!r)
		return -ENOMEM;
	INIT_WORK(&r->work, lkpi_reprobe_work);
	r->pdev = to_pci_dev(dev);
	r->release_only = release_only;
	r->restore = restore;
	schedule_work(&r->work);
	return 0;
}

const struct bus_type pci_bus_type = { .name = "pci" };

int device_reprobe(struct device *dev)
{
	if (dev->bus != &pci_bus_type)
		return -EOPNOTSUPP;
	return lkpi_queue_reprobe(dev, false, false);
}

void device_release_driver(struct device *dev)
{
	if (dev->bus != &pci_bus_type)
		return;		/* non-bus devices (class devices) have no driver */
	lkpi_queue_reprobe(dev, true, false);
}
