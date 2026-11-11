/*
 * Shared-INTx ownership check for iwlwifi, and its module settings for
 * the Windows build.
 *
 * iwlwifi's hard handler (iwl_pcie_isr) claims every interrupt and masks
 * the NIC, trusting the threaded handler to sort it out. On Windows XP
 * the line is often shared (typically with USB controllers), and a
 * foreign interrupt during firmware load is fatal: the threaded handler
 * finds nothing (inta == 0) and only re-enables interrupts when
 * STATUS_INT_ENABLED is set, which it is not while the firmware loads.
 * CSR_INT_MASK stays 0, the "chunk done" / ALIVE interrupt never fires,
 * and the load times out after 5 s.
 *
 * So before running the hard handler, look at the NIC: it can only be
 * asserting INTx if an enabled cause is pending (CSR_INT & CSR_INT_MASK)
 * or an ICT entry is waiting. Otherwise the interrupt belongs to someone
 * else and is left to the next ISR on the line.
 *
 * Linux-side code built with the iwlwifi include path.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/module.h>
#include <linux/interrupt.h>
#include "iwl-trans.h"
#include "iwl-csr.h"
#include "pcie/internal.h"
#include "iwl-modparams.h"

/* called at DIRQL: MMIO and memory reads only */
static bool iwl_intx_is_ours(void *dev_id)
{
	struct iwl_trans *trans = dev_id;
	struct iwl_trans_pcie *trans_pcie = IWL_TRANS_GET_PCIE_TRANS(trans);
	u32 mask, inta;

	if (trans_pcie->msix_enabled)
		return true;		/* MSI-X vectors are never shared */
	if (trans_pcie->use_ict && trans_pcie->ict_tbl &&
	    READ_ONCE(trans_pcie->ict_tbl[trans_pcie->ict_index]))
		return true;
	mask = iwl_trans_pcie_read32(trans, CSR_INT_MASK);
	inta = iwl_trans_pcie_read32(trans, CSR_INT);
	if (inta == 0xffffffff || mask == 0xffffffff)
		return false;		/* device gone: cannot be asserting */
	return (inta & mask) != 0;
}

static int __init iwl_intx_init(void)
{
	lkpi_irq_register_ownership_check(iwl_pcie_isr, iwl_intx_is_ours);
	/*
	 * A card that stops answering (reads of 0xffffffff, e.g. after it
	 * reset itself) is "removed": lkpi restores its PCI config and
	 * probes it again (pci_stop_and_remove_bus_device). Off by default
	 * on Linux, where nothing would bring it back.
	 */
	iwlwifi_mod_params.remove_when_gone = true;
	return 0;
}
module_init(iwl_intx_init);

/*
 * Adapter properties that are iwlwifi module parameters (global: the last
 * adapter initialized sets them). Called before the card is probed.
 *  agg: 0 A-MPDU aggregation on, 1 transmit aggregation off, 2 all off
 *  bt_coex: Bluetooth coexistence (7000/8000/9000 series with Bluetooth)
 */
void axw_iwl_params(unsigned int agg, unsigned int bt_coex)
{
	iwlwifi_mod_params.disable_11n &= ~(IWL_DISABLE_HT_TXAGG | IWL_DISABLE_HT_RXAGG);
	if (agg >= 1)
		iwlwifi_mod_params.disable_11n |= IWL_DISABLE_HT_TXAGG;
	if (agg >= 2)
		iwlwifi_mod_params.disable_11n |= IWL_DISABLE_HT_RXAGG;
	iwlwifi_mod_params.bt_coex_active = bt_coex != 0;
	pr_info("iwlwifi: aggregation %s, Bluetooth coexistence %s\n",
		agg >= 2 ? "off" : agg ? "receive only" : "on", bt_coex ? "on" : "off");
}
