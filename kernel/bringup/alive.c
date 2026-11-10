/*
 * "alive" test op mode for hardware bring-up.
 *
 * Registers under both op-mode names iwlwifi knows ("iwlmvm" for the
 * 7260 and later, "iwldvm" for the older 1000-6000 series), so it is
 * started after the firmware file is parsed. It configures the
 * transport, boots the firmware image and waits for the ALIVE
 * notification, then logs the result and powers the device down again.
 * No mac80211 involved.
 *
 * Linux-side code: built with the iwlwifi include paths.
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/pci.h>
#include <linux/interrupt.h>
#include "iwl-drv.h"
#include "iwl-trans.h"
#include "iwl-op-mode.h"
#include "iwl-prph.h"
#include "iwl-csr.h"
#include "iwl-modparams.h"
#include "fw/img.h"
#include "fw/notif-wait.h"
#include "fw/api/alive.h"
#include "fw/api/commands.h"
#include "fw/api/txq.h"
#include "fw/api/rx.h"
#include "fw/file.h"

/* DVM-era values (dvm/commands.h), not exported by a shared header */
#define AXW_DVM_CMD_QUEUE	4	/* IWL_DEFAULT_CMD_QUEUE_NUM */
#define AXW_DVM_CMD_FIFO	7	/* IWLAGN_CMD_FIFO_NUM */

struct axw_dvm_alive {		/* struct iwl_alive_resp */
	u8 ucode_minor;
	u8 ucode_major;
	__le16 reserved1;
	u8 sw_rev[8];
	u8 ver_type;
	u8 ver_subtype;
	__le16 reserved2;
	__le32 log_event_table_ptr;
	__le32 error_event_table_ptr;
	__le32 timestamp;
	__le32 is_valid;
} __packed;

#define ALIVE_TIMEOUT	(2 * HZ)

struct axw_alive {
	bool dvm;
	struct iwl_trans *trans;
	const struct iwl_fw *fw;
	struct iwl_notif_wait_data notif_wait;
};

struct axw_alive_result {
	bool dvm;
	bool seen;
	u16 status, flags;
	u32 lmac_major, lmac_minor;
	unsigned int len;
};

#define AXW(op_mode) ((struct axw_alive *)(op_mode)->op_mode_specific)

static const struct iwl_op_mode_ops axw_alive_ops;

static bool axw_alive_fn(struct iwl_notif_wait_data *notif_wait,
			 struct iwl_rx_packet *pkt, void *data)
{
	struct axw_alive_result *r = data;
	unsigned int len = iwl_rx_packet_payload_len(pkt);
	const struct iwl_alive_ntf_v3 *a = (const void *)pkt->data;

	(void)notif_wait;
	r->seen = true;
	r->len = len;
	if (r->dvm) {
		const struct axw_dvm_alive *d = (const void *)pkt->data;

		if (len >= sizeof(*d)) {
			/* DVM firmware has no status word; is_valid == 1 means OK */
			r->status = le32_to_cpu(d->is_valid) == 1 ? IWL_ALIVE_STATUS_OK
								  : IWL_ALIVE_STATUS_ERR;
			r->flags = d->ver_subtype;
			r->lmac_major = d->ucode_major;
			r->lmac_minor = d->ucode_minor;
		}
	} else if (len >= sizeof(*a)) {
		r->status = le16_to_cpu(a->status);
		r->flags = le16_to_cpu(a->flags);
		r->lmac_major = le32_to_cpu(a->lmac_data.ucode_major);
		r->lmac_minor = le32_to_cpu(a->lmac_data.ucode_minor);
	}
	return true;
}

/* bring-up diagnostics: interrupt path counters and key registers */
static void axw_dump_state(struct iwl_trans *trans, const char *why)
{
	struct pci_dev *pdev = to_pci_dev(trans->dev);

	IWL_ERR(trans, "axwin: state after %s:\n", why);
	lkpi_irq_debug_dump(pdev->irq);
	IWL_ERR(trans, "axwin: CSR_INT 0x%08x INT_MASK 0x%08x FH_INT 0x%08x GP_CNTRL 0x%08x ICT 0x%08x\n",
		iwl_trans_read32(trans, CSR_INT), iwl_trans_read32(trans, CSR_INT_MASK),
		iwl_trans_read32(trans, CSR_FH_INT_STATUS), iwl_trans_read32(trans, CSR_GP_CNTRL),
		iwl_trans_read32(trans, CSR_DRAM_INT_TBL_REG));
}

static int axw_run_alive_test(struct axw_alive *a)
{
	static const u16 alive_cmd[] = { UCODE_ALIVE_NTFY };
	struct iwl_notification_wait alive_wait;
	struct axw_alive_result r = { .dvm = a->dvm };
	struct iwl_trans *trans = a->trans;
	enum iwl_ucode_type type;
	int ret;

	type = trans->mac_cfg->device_family >= IWL_DEVICE_FAMILY_22000 ?
		IWL_UCODE_REGULAR : IWL_UCODE_INIT;	/* unified vs. INIT image */

	ret = iwl_trans_start_hw(trans);
	if (ret) {
		IWL_ERR(trans, "axwin: start_hw failed: %d\n", ret);
		return ret;
	}
	iwl_init_notification_wait(&a->notif_wait, &alive_wait, alive_cmd,
				   ARRAY_SIZE(alive_cmd), axw_alive_fn, &r);
	ret = iwl_trans_start_fw(trans, a->fw, type, true);
	if (ret) {
		IWL_ERR(trans, "axwin: start_fw failed: %d\n", ret);
		axw_dump_state(trans, "start_fw failure");
		iwl_remove_notification(&a->notif_wait, &alive_wait);
		return ret;
	}
	ret = iwl_wait_notification(&a->notif_wait, &alive_wait, ALIVE_TIMEOUT);
	if (ret) {
		IWL_ERR(trans, "axwin: no ALIVE from firmware (%d)\n", ret);
		axw_dump_state(trans, "ALIVE timeout");
		if (trans->mac_cfg->device_family >= IWL_DEVICE_FAMILY_22000)
			IWL_ERR(trans, "axwin: SecBoot CPU1 0x%x CPU2 0x%x\n",
				iwl_trans_read_umac_prph(trans, UMAG_SB_CPU_1_STATUS),
				iwl_trans_read_umac_prph(trans, UMAG_SB_CPU_2_STATUS));
	} else {
		char ver[24];

		/* newer firmware carries a git hash as the minor number */
		snprintf(ver, sizeof(ver), r.lmac_major >= 35 ? "%u.%08x" : "%u.%u",
			 r.lmac_major, r.lmac_minor);
		IWL_INFO(trans,
			 "axwin: firmware ALIVE: status 0x%04x (%s) flags 0x%04x, LMAC %s, %u bytes\n",
			 r.status, r.status == IWL_ALIVE_STATUS_OK ? "OK" : "ERROR",
			 r.flags, ver, r.len);
		if (r.status != IWL_ALIVE_STATUS_OK)
			ret = -EIO;
	}
	iwl_trans_stop_device(trans);
	return ret;
}

static struct iwl_op_mode *axw_start_common(struct iwl_trans *trans, const struct iwl_fw *fw,
					    const struct iwl_op_mode_ops *ops, bool dvm)
{
	struct iwl_op_mode *op_mode;
	struct axw_alive *a;

	op_mode = kzalloc(sizeof(*op_mode) + sizeof(*a), GFP_KERNEL);
	if (!op_mode)
		return ERR_PTR(-ENOMEM);
	op_mode->ops = ops;
	a = AXW(op_mode);
	a->dvm = dvm;
	a->trans = trans;
	a->fw = fw;

	IWL_INFO(trans, "axwin: %s firmware %s, starting alive test\n",
		 dvm ? "DVM" : "MVM", fw->fw_version);

	trans->conf.rx_buf_size = IWL_AMSDU_4K;
	trans->conf.rx_mpdu_cmd = REPLY_RX_MPDU_CMD;
	if (dvm) {
		/* as in dvm/main.c */
		trans->conf.cmd_queue = AXW_DVM_CMD_QUEUE;
		trans->conf.cmd_fifo = AXW_DVM_CMD_FIFO;
		trans->conf.rx_mpdu_cmd_hdr_size = sizeof(struct iwl_rx_mpdu_res_start);
	} else {
		/* as in mvm/ops.c */
		trans->conf.wide_cmd_header = true;
		trans->conf.cmd_queue = IWL_MVM_DQA_CMD_QUEUE;
		trans->conf.cmd_fifo = IWL_MVM_TX_FIFO_CMD;
		trans->conf.scd_set_active = true;
		if (trans->mac_cfg->mq_rx_supported)
			trans->conf.rx_mpdu_cmd_hdr_size =
				trans->mac_cfg->device_family >= IWL_DEVICE_FAMILY_AX210 ?
				sizeof(struct iwl_rx_mpdu_desc) : IWL_RX_DESC_SIZE_V1;
		else
			trans->conf.rx_mpdu_cmd_hdr_size = sizeof(struct iwl_rx_mpdu_res_start);
	}
	iwl_trans_op_mode_enter(trans, op_mode);
	iwl_notification_wait_init(&a->notif_wait);

	axw_run_alive_test(a);	/* result is in the log; keep the op mode bound */
	return op_mode;
}

static const struct iwl_op_mode_ops axw_dvm_ops;

static struct iwl_op_mode *axw_start_mvm(struct iwl_trans *trans, const struct iwl_rf_cfg *cfg,
					 const struct iwl_fw *fw, struct dentry *dbgfs_dir)
{
	(void)cfg; (void)dbgfs_dir;
	return axw_start_common(trans, fw, &axw_alive_ops, false);
}

static struct iwl_op_mode *axw_start_dvm(struct iwl_trans *trans, const struct iwl_rf_cfg *cfg,
					 const struct iwl_fw *fw, struct dentry *dbgfs_dir)
{
	(void)cfg; (void)dbgfs_dir;
	return axw_start_common(trans, fw, &axw_dvm_ops, true);
}

static void axw_stop(struct iwl_op_mode *op_mode)
{
	struct axw_alive *a = AXW(op_mode);

	iwl_trans_op_mode_leave(a->trans);
	kfree(op_mode);
}

static void axw_rx(struct iwl_op_mode *op_mode, struct napi_struct *napi,
		   struct iwl_rx_cmd_buffer *rxb)
{
	struct iwl_rx_packet *pkt = rxb_addr(rxb);

	(void)napi;
	iwl_notification_wait_notify(&AXW(op_mode)->notif_wait, pkt);
}

static void axw_rx_rss(struct iwl_op_mode *op_mode, struct napi_struct *napi,
		       struct iwl_rx_cmd_buffer *rxb, unsigned int queue)
{
	(void)queue;
	axw_rx(op_mode, napi, rxb);
}

static void axw_queue_noop(struct iwl_op_mode *op_mode, int queue)
{
	(void)op_mode; (void)queue;
}

static bool axw_hw_rf_kill(struct iwl_op_mode *op_mode, bool state)
{
	IWL_INFO(AXW(op_mode)->trans, "axwin: RF kill switch %s\n", state ? "ON" : "off");
	return false;
}

static void axw_free_skb(struct iwl_op_mode *op_mode, struct sk_buff *skb)
{
	(void)op_mode;
	kfree_skb(skb);
}

static void axw_nic_error(struct iwl_op_mode *op_mode, enum iwl_fw_error_type type)
{
	IWL_ERR(AXW(op_mode)->trans, "axwin: firmware error (type %d)\n", type);
	iwl_abort_notification_waits(&AXW(op_mode)->notif_wait);
}

/*
 * Radio configuration from the firmware's PHY config TLV, as in
 * iwl_mvm_nic_config(). The AX210 and later do not need it. For DVM the
 * values come from the EEPROM, which this test does not read; the INIT
 * firmware boots without them.
 */
static void axw_nic_config(struct iwl_op_mode *op_mode)
{
	struct axw_alive *a = AXW(op_mode);
	struct iwl_trans *trans = a->trans;
	u32 phy = a->fw->phy_config, reg_val;

	if (a->dvm || trans->mac_cfg->device_family >= IWL_DEVICE_FAMILY_AX210)
		return;

	reg_val = CSR_HW_REV_STEP_DASH(trans->info.hw_rev);
	reg_val |= ((phy & FW_PHY_CFG_RADIO_TYPE) >> FW_PHY_CFG_RADIO_TYPE_POS)
			<< CSR_HW_IF_CONFIG_REG_POS_PHY_TYPE;
	reg_val |= ((phy & FW_PHY_CFG_RADIO_STEP) >> FW_PHY_CFG_RADIO_STEP_POS)
			<< CSR_HW_IF_CONFIG_REG_POS_PHY_STEP;
	reg_val |= ((phy & FW_PHY_CFG_RADIO_DASH) >> FW_PHY_CFG_RADIO_DASH_POS)
			<< CSR_HW_IF_CONFIG_REG_POS_PHY_DASH;
	if (trans->mac_cfg->device_family < IWL_DEVICE_FAMILY_8000)
		reg_val |= CSR_HW_IF_CONFIG_REG_BIT_RADIO_SI;

	iwl_trans_set_bits_mask(trans, CSR_HW_IF_CONFIG_REG,
				CSR_HW_IF_CONFIG_REG_MSK_MAC_STEP_DASH |
				CSR_HW_IF_CONFIG_REG_MSK_PHY_TYPE |
				CSR_HW_IF_CONFIG_REG_MSK_PHY_STEP |
				CSR_HW_IF_CONFIG_REG_MSK_PHY_DASH |
				CSR_HW_IF_CONFIG_REG_BIT_RADIO_SI |
				CSR_HW_IF_CONFIG_REG_BIT_MAC_SI |
				CSR_HW_IF_CONFIG_REG_D3_DEBUG,
				reg_val);

	/* W/A from mvm: keep ME ownership after early PCIe power-off */
	if (!trans->mac_cfg->base->apmg_not_supported)
		iwl_trans_set_bits_mask_prph(trans, APMG_PS_CTRL_REG,
					     APMG_PS_CTRL_EARLY_PWR_OFF_RESET_DIS,
					     ~APMG_PS_CTRL_EARLY_PWR_OFF_RESET_DIS);
}

#define AXW_COMMON_OPS							\
	.stop = axw_stop,						\
	.rx = axw_rx,							\
	.rx_rss = axw_rx_rss,						\
	.queue_full = axw_queue_noop,					\
	.queue_not_full = axw_queue_noop,				\
	.hw_rf_kill = axw_hw_rf_kill,					\
	.free_skb = axw_free_skb,					\
	.nic_error = axw_nic_error,					\
	.nic_config = axw_nic_config

static const struct iwl_op_mode_ops axw_dvm_ops = {
	.start = axw_start_dvm,
	AXW_COMMON_OPS,
};

static const struct iwl_op_mode_ops axw_alive_ops = {
	.start = axw_start_mvm,
	AXW_COMMON_OPS,
};

static int __init axw_alive_init(void)
{
	int ret;

	/* bring-up: log firmware loading, interrupts and general info */
	iwlwifi_mod_params.debug_level |= IWL_DL_FW | IWL_DL_ISR | IWL_DL_INFO;
	ret = iwl_opmode_register("iwlmvm", &axw_alive_ops);

	if (!ret)
		ret = iwl_opmode_register("iwldvm", &axw_dvm_ops);
	return ret;
}
late_initcall(axw_alive_init);	/* after iwlwifi's own init */

static void __exit axw_alive_exit(void)
{
	iwl_opmode_deregister("iwldvm");
	iwl_opmode_deregister("iwlmvm");
}
lkpi_late_exitcall(axw_alive_exit);
