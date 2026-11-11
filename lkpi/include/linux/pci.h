/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_PCI_H
#define LKPI_LINUX_PCI_H

#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/mod_devicetable.h>
#include <linux/pci_regs.h>
#include <linux/pci_ids.h>
#include <linux/io.h>
#include <linux/interrupt.h>
#include <linux/dma-mapping.h>
#include <linux/dmapool.h>
#include <linux/pm.h>
#include <linux/module.h>
struct pci_dev;
struct pci_bus {
	struct pci_bus	*parent;
	struct pci_dev	*self;		/* bridge device for this bus */
	unsigned char	number;
};
#define PCI_NUM_RESOURCES 7
extern const struct bus_type pci_bus_type;
struct pci_dev {
	struct device	dev;
	struct pci_bus	*bus;
	unsigned int	devfn;
	unsigned short	vendor, device;
	unsigned short	subsystem_vendor, subsystem_device;
	unsigned int	class;
	u8		revision;
	u8		pcie_cap;
	unsigned int	irq;
	unsigned int	msi_enabled:1;
	unsigned int	msix_enabled:1;
	u64		dma_mask;
	struct pci_driver *driver;
	resource_size_t	resource_start[PCI_NUM_RESOURCES];
	resource_size_t	resource_len[PCI_NUM_RESOURCES];
	void __iomem	*iomap[PCI_NUM_RESOURCES];
	void		*lkpi_os;
};
#define to_pci_dev(n) container_of(n, struct pci_dev, dev)
struct pci_driver {
	const char *name;
	const struct pci_device_id *id_table;
	int  (*probe)(struct pci_dev *dev, const struct pci_device_id *id);
	void (*remove)(struct pci_dev *dev);
	void (*shutdown)(struct pci_dev *dev);
	struct device_driver driver;
};
#define PCI_DEVICE(vend, dev) .vendor = (vend), .device = (dev), .subvendor = PCI_ANY_ID, .subdevice = PCI_ANY_ID
#define PCI_DEVICE_SUB(vend, dev, subvend, subdev) .vendor = (vend), .device = (dev), .subvendor = (subvend), .subdevice = (subdev)
#define PCI_VDEVICE(vend, dev) .vendor = PCI_VENDOR_ID_##vend, .device = (dev), .subvendor = PCI_ANY_ID, .subdevice = PCI_ANY_ID, 0, 0
#define PCI_DEVFN(slot, func)	((((slot) & 0x1f) << 3) | ((func) & 0x07))
#define PCI_SLOT(devfn)		(((devfn) >> 3) & 0x1f)
#define PCI_FUNC(devfn)		((devfn) & 0x07)
#define PCIBIOS_SUCCESSFUL	0x00
#define PCIBIOS_DEVICE_NOT_FOUND 0x86
#define PCI_D0 0
#define PCI_D3hot 3
#define PCI_D3cold 4
typedef int pci_power_t;
#define PCI_IRQ_INTX	(1 << 0)
#define PCI_IRQ_MSI	(1 << 1)
#define PCI_IRQ_MSIX	(1 << 2)
#define PCI_IRQ_AFFINITY (1 << 3)
#define PCI_IRQ_ALL_TYPES (PCI_IRQ_INTX | PCI_IRQ_MSI | PCI_IRQ_MSIX)
#define PCIE_LINK_STATE_L0S	(1 << 0)
#define PCIE_LINK_STATE_L1	(1 << 1)
#define PCIE_LINK_STATE_CLKPM	(1 << 2)
struct msix_entry { u32 vector; u16 entry; };
/* config space (lkpi/src/pci.c, via the bus driver interface) */
int pci_read_config_byte(const struct pci_dev *dev, int where, u8 *val);
int pci_read_config_word(const struct pci_dev *dev, int where, u16 *val);
int pci_read_config_dword(const struct pci_dev *dev, int where, u32 *val);
int pci_write_config_byte(const struct pci_dev *dev, int where, u8 val);
int pci_write_config_word(const struct pci_dev *dev, int where, u16 val);
int pci_write_config_dword(const struct pci_dev *dev, int where, u32 val);
u8 pci_find_capability(struct pci_dev *dev, int cap);
u16 pci_find_ext_capability(struct pci_dev *dev, int cap);
static inline bool pci_is_pcie(struct pci_dev *dev) { return dev->pcie_cap != 0; }
int pcie_capability_read_word(struct pci_dev *dev, int pos, u16 *val);
int pcie_capability_read_dword(struct pci_dev *dev, int pos, u32 *val);
int pcie_capability_write_word(struct pci_dev *dev, int pos, u16 val);
int pcie_capability_clear_and_set_word(struct pci_dev *dev, int pos, u16 clear, u16 set);
static inline int pcie_capability_set_word(struct pci_dev *dev, int pos, u16 set) { return pcie_capability_clear_and_set_word(dev, pos, 0, set); }
static inline int pcie_capability_clear_word(struct pci_dev *dev, int pos, u16 clear) { return pcie_capability_clear_and_set_word(dev, pos, clear, 0); }
/* resources / enable */
static inline resource_size_t pci_resource_start(struct pci_dev *dev, int bar) { return dev->resource_start[bar]; }
static inline resource_size_t pci_resource_len(struct pci_dev *dev, int bar) { return dev->resource_len[bar]; }
int pci_enable_device(struct pci_dev *dev);
int pcim_enable_device(struct pci_dev *dev);
void pci_disable_device(struct pci_dev *dev);
void pci_set_master(struct pci_dev *dev);
void pci_clear_master(struct pci_dev *dev);
int pcim_request_all_regions(struct pci_dev *dev, const char *name);
void __iomem *pcim_iomap(struct pci_dev *dev, int bar, unsigned long maxlen);
void __iomem *pci_iomap(struct pci_dev *dev, int bar, unsigned long maxlen);
void pci_iounmap(struct pci_dev *dev, void __iomem *addr);
static inline void __iomem * const *pcim_iomap_table(struct pci_dev *dev) { return dev->iomap; }
int pci_assign_resource(struct pci_dev *dev, int i);
/* interrupts: XP has no MSI, so this always yields one INTx vector there */
int pci_enable_msi(struct pci_dev *dev);
void pci_disable_msi(struct pci_dev *dev);
int pci_enable_msix_range(struct pci_dev *dev, struct msix_entry *entries, int minvec, int maxvec);
void pci_disable_msix(struct pci_dev *dev);
int pci_alloc_irq_vectors(struct pci_dev *dev, unsigned int min_vecs, unsigned int max_vecs, unsigned int flags);
void pci_free_irq_vectors(struct pci_dev *dev);
int pci_irq_vector(struct pci_dev *dev, unsigned int nr);
/* driver model */
static inline void *pci_get_drvdata(struct pci_dev *pdev) { return dev_get_drvdata(&pdev->dev); }
static inline void pci_set_drvdata(struct pci_dev *pdev, void *data) { dev_set_drvdata(&pdev->dev, data); }
static inline const char *pci_name(const struct pci_dev *pdev) { return dev_name(&pdev->dev); }
int pci_register_driver(struct pci_driver *drv);
void pci_unregister_driver(struct pci_driver *drv);
#define module_pci_driver(__pci_driver) \
	static int __init __pci_driver##_init(void) { return pci_register_driver(&(__pci_driver)); } \
	module_init(__pci_driver##_init); \
	static void __exit __pci_driver##_exit(void) { pci_unregister_driver(&(__pci_driver)); } \
	module_exit(__pci_driver##_exit)
const struct pci_device_id *pci_match_id(const struct pci_device_id *ids, struct pci_dev *dev);
static inline struct pci_dev *pci_dev_get(struct pci_dev *dev) { return dev; }
static inline void pci_dev_put(struct pci_dev *dev) { (void)dev; }
struct pci_dev *pci_get_device(unsigned int vendor, unsigned int device, struct pci_dev *from);
#define for_each_pci_dev(d) while ((d = pci_get_device(PCI_ANY_ID, PCI_ANY_ID, d)) != NULL)
struct pci_dev *pci_get_slot(struct pci_bus *bus, unsigned int devfn);
struct pci_dev *pci_get_domain_bus_and_slot(int domain, unsigned int bus, unsigned int devfn);
static inline int pci_domain_nr(struct pci_bus *bus) { (void)bus; return 0; }
static inline struct pci_dev *pci_upstream_bridge(struct pci_dev *dev) { return dev->bus ? dev->bus->self : NULL; }
static inline struct pci_dev *pcie_find_root_port(struct pci_dev *dev) { (void)dev; return NULL; }
/* power / reset / hotplug-style recovery */
int pci_disable_link_state(struct pci_dev *pdev, int state);
static inline bool pci_pme_capable(struct pci_dev *dev, pci_power_t state) { (void)dev; (void)state; return false; }
static inline int pci_set_power_state(struct pci_dev *dev, pci_power_t state) { (void)dev; (void)state; return 0; }
static inline int pci_save_state(struct pci_dev *dev) { (void)dev; return 0; }
static inline void pci_restore_state(struct pci_dev *dev) { (void)dev; }
static inline int pci_wake_from_d3(struct pci_dev *dev, bool enable) { (void)dev; (void)enable; return 0; }
int pci_reset_function(struct pci_dev *dev);
void pci_stop_and_remove_bus_device(struct pci_dev *dev);
unsigned int pci_rescan_bus(struct pci_bus *bus);
void pci_lock_rescan_remove(void);
void pci_unlock_rescan_remove(void);
static inline bool pci_dev_is_disconnected(const struct pci_dev *dev) { (void)dev; return false; }
static inline bool pci_device_is_present(struct pci_dev *pdev) { (void)pdev; return true; }
#define pci_printk(level, pdev, fmt, arg...) dev_printk(level, &(pdev)->dev, fmt, ##arg)
#define pci_emerg(pdev, fmt, arg...)	dev_emerg(&(pdev)->dev, fmt, ##arg)
#define pci_alert(pdev, fmt, arg...)	dev_alert(&(pdev)->dev, fmt, ##arg)
#define pci_crit(pdev, fmt, arg...)	dev_crit(&(pdev)->dev, fmt, ##arg)
#define pci_err(pdev, fmt, arg...)	dev_err(&(pdev)->dev, fmt, ##arg)
#define pci_warn(pdev, fmt, arg...)	dev_warn(&(pdev)->dev, fmt, ##arg)
#define pci_notice(pdev, fmt, arg...)	dev_notice(&(pdev)->dev, fmt, ##arg)
#define pci_info(pdev, fmt, arg...)	dev_info(&(pdev)->dev, fmt, ##arg)
#define pci_dbg(pdev, fmt, arg...)	dev_dbg(&(pdev)->dev, fmt, ##arg)

#endif
