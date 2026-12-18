// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (c) 2026 Jun Yan <jerrysteve1101@gmail.com>
 *
 * SDHCI driver for the DWCMSHC controllers found on the Hi3519DV500 SoC.
 *
 * The controller itself is driven by the generic SDHCI core.  This glue
 * handles the SoC integration: the CRG reset lines, the drive/sample phase
 * selectors, the eMMC specific controller register and the pinctrl speed
 * states.  The card clock is provided through the CRG clock driver.
 */

#include <clk.h>
#include <dm.h>
#include <dm/pinctrl.h>
#include <mmc.h>
#include <regmap.h>
#include <reset.h>
#include <sdhci.h>
#include <syscon.h>
#include <asm/io.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/errno.h>

#define HI3519DV500_MMC_BASE			0x10020000
#define HI3519DV500_MMC_STRIDE			0x10000
#define HI3519DV500_CRG_MMC_STRIDE		0x100
#define HI3519DV500_CRG_MMC_BASE		0x34c0
#define HI3519DV500_CRG_MMC_DRV_DLL		0x08
#define HI3519DV500_CRG_MMC_SAMPL_DLL		0x18

#define HI3519DV500_CRG_P4_DLL_LOCKED		BIT(9)
#define HI3519DV500_CRG_SAMPL_DLL_READY		BIT(12)
#define HI3519DV500_DLL_LOCK_TIMEOUT_MS		100

#define HI3519DV500_CRG_DRV_PHASE_SHIFT		15
#define HI3519DV500_CRG_DRV_PHASE_MASK		GENMASK(19, 15)

/* Vendor specific DWCMSHC registers */
#define HI3519DV500_SDHCI_AXI_MBIIU_CTRL	0x510
#define HI3519DV500_SDHCI_UNDEF_INCR_EN		BIT(0)

#define HI3519DV500_SDHCI_EMMC_CTRL		0x52c
#define HI3519DV500_SDHCI_CARD_IS_EMMC		BIT(0)

#define HI3519DV500_SDHCI_AT_CTRL		0x540
#define HI3519DV500_SDHCI_SAMPLE_EN		BIT(4)

#define HI3519DV500_SDHCI_AT_STAT		0x544
#define HI3519DV500_SDHCI_PHASE_SEL_MASK	GENMASK(7, 0)

#define HI3519DV500_SDHCI_EMMC_HW_RESET		0x534
#define HI3519DV500_SDHCI_EMMC_RESET_RELEASE	1

#define HI3519DV500_MMC_INPUT_CLK		200000000
#define HI3519DV500_MMC_MAX_FREQ		52000000
#define HI3519DV500_MMC_MIN_FREQ		400000

/* Drive and sample phases, in 1/32 of a clock period */
#define HI3519DV500_MMC_DRV_PHASE		16
#define HI3519DV500_MMC_SAMPLE_PHASE_LEGACY	0
#define HI3519DV500_MMC_SAMPLE_PHASE_HS		4

struct hi3519dv500_sdhci_plat {
	struct mmc_config cfg;
	struct mmc mmc;
	struct clk core_clk;
	struct clk bus_clk;
	struct reset_ctl crg_rst;
	struct reset_ctl crg_tx_rst;
	struct reset_ctl crg_rx_rst;
	struct reset_ctl dll_rst;
	struct regmap *crg_regmap;
	u32 crg_offset;
	bool is_emmc;
	bool hw_reset_done;
};

static u32 hi3519dv500_sdhci_crg_offset(struct hi3519dv500_sdhci_plat *plat,
					u32 offset)
{
	return HI3519DV500_CRG_MMC_BASE + plat->crg_offset + offset;
}

static int hi3519dv500_sdhci_crg_update(struct hi3519dv500_sdhci_plat *plat,
					u32 offset, u32 mask, u32 val)
{
	return regmap_update_bits(plat->crg_regmap,
				  hi3519dv500_sdhci_crg_offset(plat, offset),
				  mask, val);
}

static void hi3519dv500_sdhci_crg_init(struct hi3519dv500_sdhci_plat *plat)
{
	/* Reset the controller, then release the DLL once the clock is set */
	reset_assert(&plat->crg_rst);
	reset_assert(&plat->crg_tx_rst);
	reset_assert(&plat->crg_rx_rst);
	udelay(25);

	reset_deassert(&plat->crg_rst);
	reset_deassert(&plat->crg_tx_rst);
	reset_deassert(&plat->crg_rx_rst);
}

static int hi3519dv500_sdhci_dll_relock(struct hi3519dv500_sdhci_plat *plat)
{
	int timeout = HI3519DV500_DLL_LOCK_TIMEOUT_MS;

	reset_assert(&plat->dll_rst);
	udelay(1);
	reset_deassert(&plat->dll_rst);

	do {
		u32 offset = hi3519dv500_sdhci_crg_offset(plat,
					HI3519DV500_CRG_MMC_SAMPL_DLL);
		u32 val;
		int ret;

		ret = regmap_read(plat->crg_regmap, offset, &val);
		if (ret)
			return ret;

		if ((val & (HI3519DV500_CRG_P4_DLL_LOCKED |
			    HI3519DV500_CRG_SAMPL_DLL_READY)) ==
		    (HI3519DV500_CRG_P4_DLL_LOCKED |
		     HI3519DV500_CRG_SAMPL_DLL_READY))
			return 0;

		udelay(1000);
	} while (--timeout);

	return -ETIMEDOUT;
}

static void hi3519dv500_sdhci_set_phase(struct sdhci_host *host, u32 drv,
					u32 sample)
{
	struct udevice *dev = host->mmc->dev;
	struct hi3519dv500_sdhci_plat *plat = dev_get_plat(dev);
	u32 reg;

	hi3519dv500_sdhci_crg_update(plat, HI3519DV500_CRG_MMC_DRV_DLL,
				     HI3519DV500_CRG_DRV_PHASE_MASK,
				     drv << HI3519DV500_CRG_DRV_PHASE_SHIFT);

	reg = sdhci_readl(host, HI3519DV500_SDHCI_AT_CTRL);
	reg |= HI3519DV500_SDHCI_SAMPLE_EN;
	sdhci_writel(host, reg, HI3519DV500_SDHCI_AT_CTRL);

	reg = sdhci_readl(host, HI3519DV500_SDHCI_AT_STAT);
	reg &= ~HI3519DV500_SDHCI_PHASE_SEL_MASK;
	reg |= sample;
	sdhci_writel(host, reg, HI3519DV500_SDHCI_AT_STAT);

	udelay(25);
}

static void hi3519dv500_sdhci_priv_init(struct sdhci_host *host,
					struct hi3519dv500_sdhci_plat *plat)
{
	u32 reg;

	reg = sdhci_readl(host, HI3519DV500_SDHCI_AXI_MBIIU_CTRL);
	reg &= ~HI3519DV500_SDHCI_UNDEF_INCR_EN;
	sdhci_writel(host, reg, HI3519DV500_SDHCI_AXI_MBIIU_CTRL);

	if (plat->is_emmc) {
		reg = sdhci_readl(host, HI3519DV500_SDHCI_EMMC_CTRL);
		reg |= HI3519DV500_SDHCI_CARD_IS_EMMC;
		sdhci_writel(host, reg, HI3519DV500_SDHCI_EMMC_CTRL);

		/* Pulse RST_n once before the first command */
		if (!plat->hw_reset_done) {
			sdhci_writel(host, 0, HI3519DV500_SDHCI_EMMC_HW_RESET);
			udelay(10);
			sdhci_writel(host,
				     HI3519DV500_SDHCI_EMMC_RESET_RELEASE,
				     HI3519DV500_SDHCI_EMMC_HW_RESET);
			udelay(200);
			plat->hw_reset_done = true;
		} else {
			sdhci_writel(host,
				     HI3519DV500_SDHCI_EMMC_RESET_RELEASE,
				     HI3519DV500_SDHCI_EMMC_HW_RESET);
		}
	}
}

static void hi3519dv500_sdhci_set_control_reg(struct sdhci_host *host)
{
	struct udevice *dev = host->mmc->dev;
	struct hi3519dv500_sdhci_plat *plat = dev_get_plat(dev);

	/* Replacing the core callback means the generic setup has to run here */
	sdhci_set_control_reg(host);

	hi3519dv500_sdhci_priv_init(host, plat);
}

static void hi3519dv500_sdhci_select_pinctrl(struct sdhci_host *host)
{
	struct udevice *dev = host->mmc->dev;
	const char *state;

	switch (host->mmc->selected_mode) {
	case MMC_HS:
	case MMC_HS_52:
	case MMC_DDR_52:
	case SD_HS:
	case UHS_SDR12:
	case UHS_SDR25:
		state = "mmc-hs";
		break;
	case MMC_HS_200:
		state = "hs200";
		break;
	default:
		state = "default";
		break;
	}

	pinctrl_select_state(dev, state);
}

static int hi3519dv500_sdhci_set_ios_post(struct sdhci_host *host)
{
	struct udevice *dev = host->mmc->dev;
	struct hi3519dv500_sdhci_plat *plat = dev_get_plat(dev);
	u32 sample = HI3519DV500_MMC_SAMPLE_PHASE_LEGACY;
	ulong rate;
	int timeout = 20;
	u16 clk;

	if (!host->mmc->clock || host->mmc->clk_disable)
		return 0;

	switch (host->mmc->selected_mode) {
	case MMC_HS:
	case MMC_HS_52:
	case MMC_DDR_52:
	case SD_HS:
	case UHS_SDR12:
	case UHS_SDR25:
		sample = HI3519DV500_MMC_SAMPLE_PHASE_HS;
		break;
	default:
		break;
	}

	/* Stop the card clock before changing the clock source */
	clk = sdhci_readw(host, SDHCI_CLOCK_CONTROL);
	clk &= ~(SDHCI_CLOCK_CARD_EN | SDHCI_CLOCK_INT_EN);
	sdhci_writew(host, clk, SDHCI_CLOCK_CONTROL);

	rate = clk_set_rate(&plat->core_clk, host->mmc->clock);
	if (IS_ERR_VALUE(rate))
		printf("Warning: failed to set eMMC clock rate (%ld)\n",
		       (long)rate);

	hi3519dv500_sdhci_set_phase(host, HI3519DV500_MMC_DRV_PHASE, sample);

	/*
	 * The CRG mux provides the card clock directly, so the controller
	 * divider stays at 1.  The controller needs both the internal clock
	 * and the card PLL enabled before the card clock is driven out; the
	 * generic SDHCI core only sets the former.
	 */
	sdhci_writew(host, SDHCI_CLOCK_INT_EN | SDHCI_CLOCK_PLL_EN,
		     SDHCI_CLOCK_CONTROL);

	do {
		clk = sdhci_readw(host, SDHCI_CLOCK_CONTROL);
		if (clk & SDHCI_CLOCK_INT_STABLE)
			break;
		udelay(1000);
	} while (--timeout);

	if (!timeout) {
		printf("Error: eMMC internal clock did not stabilise\n");
		return -ETIMEDOUT;
	}

	if ((host->mmc->selected_mode == MMC_HS_200 ||
	     host->mmc->selected_mode == MMC_HS_400 ||
	     host->mmc->selected_mode == MMC_HS_400_ES) &&
	    hi3519dv500_sdhci_dll_relock(plat))
		printf("Warning: eMMC DLL did not lock\n");

	clk = sdhci_readw(host, SDHCI_CLOCK_CONTROL);
	sdhci_writew(host, clk | SDHCI_CLOCK_CARD_EN, SDHCI_CLOCK_CONTROL);
	udelay(75);

	hi3519dv500_sdhci_select_pinctrl(host);

	return 0;
}

static const struct sdhci_ops hi3519dv500_sdhci_ops = {
	.set_control_reg = hi3519dv500_sdhci_set_control_reg,
	.set_ios_post = hi3519dv500_sdhci_set_ios_post,
};

static int hi3519dv500_sdhci_bind(struct udevice *dev)
{
	struct hi3519dv500_sdhci_plat *plat = dev_get_plat(dev);

	return sdhci_bind(dev, &plat->mmc, &plat->cfg);
}

static int hi3519dv500_sdhci_get_resets(struct udevice *dev,
					struct hi3519dv500_sdhci_plat *plat)
{
	int ret;

	ret = reset_get_by_name(dev, "crg_reset", &plat->crg_rst);
	if (ret)
		return ret;

	ret = reset_get_by_name(dev, "crg_tx", &plat->crg_tx_rst);
	if (ret)
		return ret;

	ret = reset_get_by_name(dev, "crg_rx", &plat->crg_rx_rst);
	if (ret)
		return ret;

	return reset_get_by_name(dev, "dll_reset", &plat->dll_rst);
}

static int hi3519dv500_sdhci_probe(struct udevice *dev)
{
	struct mmc_uclass_priv *upriv = dev_get_uclass_priv(dev);
	struct hi3519dv500_sdhci_plat *plat = dev_get_plat(dev);
	struct sdhci_host *host = dev_get_priv(dev);
	fdt_addr_t addr;
	u32 instance;
	int ret;

	addr = dev_read_addr(dev);
	if (addr == FDT_ADDR_T_NONE)
		return -EINVAL;

	instance = (addr - HI3519DV500_MMC_BASE) / HI3519DV500_MMC_STRIDE;
	if (instance > 2)
		return -EINVAL;

	host->name = dev->name;
	host->ioaddr = dev_read_addr_ptr(dev);
	if (!host->ioaddr)
		return -EINVAL;

	upriv->mmc = &plat->mmc;
	host->mmc = &plat->mmc;
	host->mmc->priv = host;
	host->mmc->dev = dev;
	host->ops = &hi3519dv500_sdhci_ops;
	host->max_clk = HI3519DV500_MMC_INPUT_CLK;
	host->quirks |= SDHCI_QUIRK_NO_1_8_V;

	plat->is_emmc = dev_read_bool(dev, "non-removable");
	plat->crg_offset = instance * HI3519DV500_CRG_MMC_STRIDE;

	plat->crg_regmap = syscon_regmap_lookup_by_phandle(dev,
							   "hisilicon,crg-syscon");
	if (IS_ERR(plat->crg_regmap))
		return PTR_ERR(plat->crg_regmap);

	ret = clk_get_by_name(dev, "core", &plat->core_clk);
	if (ret)
		return ret;

	ret = clk_get_by_name(dev, "bus", &plat->bus_clk);
	if (ret)
		return ret;

	ret = hi3519dv500_sdhci_get_resets(dev, plat);
	if (ret)
		return ret;

	ret = clk_enable(&plat->core_clk);
	if (ret && ret != -ENOSYS)
		return ret;

	ret = clk_enable(&plat->bus_clk);
	if (ret && ret != -ENOSYS)
		return ret;

	hi3519dv500_sdhci_crg_init(plat);
	clk_set_rate(&plat->core_clk, 25000000);
	udelay(25);
	reset_assert(&plat->dll_rst);
	udelay(25);
	reset_deassert(&plat->dll_rst);
	hi3519dv500_sdhci_priv_init(host, plat);
	hi3519dv500_sdhci_set_phase(host, HI3519DV500_MMC_DRV_PHASE,
				    HI3519DV500_MMC_SAMPLE_PHASE_LEGACY);

	ret = mmc_of_parse(dev, &plat->cfg);
	if (ret)
		return ret;

	ret = sdhci_setup_cfg(&plat->cfg, host, HI3519DV500_MMC_MAX_FREQ,
			      HI3519DV500_MMC_MIN_FREQ);
	if (ret)
		return ret;

	return sdhci_probe(dev);
}

static const struct udevice_id hi3519dv500_sdhci_ids[] = {
	{ .compatible = "hisilicon,hi3519dv500-dwcmshc" },
	{ }
};

U_BOOT_DRIVER(hi3519dv500_sdhci) = {
	.name = "hi3519dv500_sdhci",
	.id = UCLASS_MMC,
	.of_match = hi3519dv500_sdhci_ids,
	.bind = hi3519dv500_sdhci_bind,
	.probe = hi3519dv500_sdhci_probe,
	.priv_auto = sizeof(struct sdhci_host),
	.plat_auto = sizeof(struct hi3519dv500_sdhci_plat),
	.ops = &sdhci_ops,
};
