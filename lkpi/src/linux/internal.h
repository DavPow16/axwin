/* Shared declarations between lkpi Linux-side runtime files. */
#ifndef LKPI_INTERNAL_H
#define LKPI_INTERNAL_H

#include <linux/pci.h>
#include <lkpi/os.h>

/* pci.c */
struct lkpi_pci_dev {
	struct pci_dev		pdev;
	struct pci_bus		bus;
	struct lkpi_os_pci_glue	glue;
	struct list_head	list;
};
static inline struct lkpi_pci_dev *to_lkpi_pci(struct pci_dev *p)
{
	return container_of(p, struct lkpi_pci_dev, pdev);
}
struct lkpi_pci_dev *lkpi_pci_find_irq(unsigned int irq);

/* init hooks */
void lkpi_time_init(void);
void lkpi_time_exit(void);
int lkpi_workqueue_init(void);
void lkpi_workqueue_exit(void);
void lkpi_rcu_exit(void);
void lkpi_dma_exit(void);

#endif
