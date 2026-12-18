// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (c) 2026 Jun Yan <jerrysteve1101@gmail.com>
 *
 * Clock driver for the HiSilicon Hi3519DV500 CRG (clock and reset
 * generator).  The clock tree is described by the same tables as the Linux
 * driver: fixed-rate root clocks, muxes selecting one of those roots and
 * gate clocks in front of the peripherals.
 */

#include <clk.h>
#include <clk-uclass.h>
#include <dm.h>
#include <dm/lists.h>
#include <linux/bitops.h>
#include <linux/io.h>

#include <dt-bindings/clock/hi3519dv500-clock.h>

#define HI3519DV500_CRG_BASE		0x11010000

struct hi3519dv500_clk_fixed {
	u32 id;
	unsigned long rate;
};

struct hi3519dv500_clk_mux {
	u32 id;
	u32 offset;
	u8 shift;
	u8 width;
	const u32 *parent_ids;
	u8 num_parents;
};

struct hi3519dv500_clk_gate {
	u32 id;
	u32 offset;
	u8 bit;
	u32 parent_id;
};

struct hi3519dv500_clk_priv {
	void __iomem *base;
};

static const struct hi3519dv500_clk_fixed hi3519dv500_fixed_clks[] = {
	{ HI3519DV500_FIXED_2400M,	2400000000UL },
	{ HI3519DV500_FIXED_1200M,	1200000000UL },
	{ HI3519DV500_FIXED_1188M,	1188000000UL },
	{ HI3519DV500_FIXED_896M,	896000000UL },
	{ HI3519DV500_FIXED_800M,	800000000UL },
	{ HI3519DV500_FIXED_792M,	792000000UL },
	{ HI3519DV500_FIXED_786M,	786000000UL },
	{ HI3519DV500_FIXED_750M,	750000000UL },
	{ HI3519DV500_FIXED_700M,	700000000UL },
	{ HI3519DV500_FIXED_672M,	672000000UL },
	{ HI3519DV500_FIXED_600M,	600000000UL },
	{ HI3519DV500_FIXED_594M,	594000000UL },
	{ HI3519DV500_FIXED_560M,	560000000UL },
	{ HI3519DV500_FIXED_500M,	500000000UL },
	{ HI3519DV500_FIXED_475M,	475000000UL },
	{ HI3519DV500_FIXED_396M,	396000000UL },
	{ HI3519DV500_FIXED_300M,	300000000UL },
	{ HI3519DV500_FIXED_297M,	297000000UL },
	{ HI3519DV500_FIXED_257M,	257000000UL },
	{ HI3519DV500_FIXED_250M,	250000000UL },
	{ HI3519DV500_FIXED_200M,	200000000UL },
	{ HI3519DV500_FIXED_198M,	198000000UL },
	{ HI3519DV500_FIXED_187P_5M,	187500000UL },
	{ HI3519DV500_FIXED_150M,	150000000UL },
	{ HI3519DV500_FIXED_148P_5M,	148500000UL },
	{ HI3519DV500_FIXED_134M,	134000000UL },
	{ HI3519DV500_FIXED_108M,	108000000UL },
	{ HI3519DV500_FIXED_100M,	100000000UL },
	{ HI3519DV500_FIXED_99M,	99000000UL },
	{ HI3519DV500_FIXED_74P_25M,	74250000UL },
	{ HI3519DV500_FIXED_72M,	72000000UL },
	{ HI3519DV500_FIXED_64M,	64000000UL },
	{ HI3519DV500_FIXED_60M,	60000000UL },
	{ HI3519DV500_FIXED_54M,	54000000UL },
	{ HI3519DV500_FIXED_50M,	50000000UL },
	{ HI3519DV500_FIXED_49P_5M,	49500000UL },
	{ HI3519DV500_FIXED_37P_125M,	37125000UL },
	{ HI3519DV500_FIXED_36M,	36000000UL },
	{ HI3519DV500_FIXED_27M,	27000000UL },
	{ HI3519DV500_FIXED_25M,	25000000UL },
	{ HI3519DV500_FIXED_24M,	24000000UL },
	{ HI3519DV500_FIXED_12M,	12000000UL },
	{ HI3519DV500_FIXED_12P_288M,	12288000UL },
	{ HI3519DV500_FIXED_6M,		6000000UL },
	{ HI3519DV500_FIXED_3M,		3000000UL },
	{ HI3519DV500_FIXED_1P_6M,	1600000UL },
	{ HI3519DV500_FIXED_400K,	400000UL },
	{ HI3519DV500_FIXED_100K,	100000UL },
};

static const u32 hi3519dv500_fmc_mux_parents[] = {
	HI3519DV500_FIXED_24M, HI3519DV500_FIXED_100M,
	HI3519DV500_FIXED_150M, HI3519DV500_FIXED_198M,
	HI3519DV500_FIXED_250M, HI3519DV500_FIXED_300M,
	HI3519DV500_FIXED_396M,
};

static const u32 hi3519dv500_mmc_mux_parents[] = {
	HI3519DV500_FIXED_400K, HI3519DV500_FIXED_25M,
	HI3519DV500_FIXED_50M, HI3519DV500_FIXED_100M,
	HI3519DV500_FIXED_150M, HI3519DV500_FIXED_187P_5M,
	HI3519DV500_FIXED_200M,
};

static const u32 hi3519dv500_uart_mux_parents[] = {
	HI3519DV500_FIXED_100M, HI3519DV500_FIXED_50M,
	HI3519DV500_FIXED_24M, HI3519DV500_FIXED_3M,
};

static const u32 hi3519dv500_i2c_mux_parents[] = {
	HI3519DV500_FIXED_50M, HI3519DV500_FIXED_100M,
};

static const u32 hi3519dv500_pwm_mux_parents[] = {
	HI3519DV500_FIXED_198M,
};

#define HI3519DV500_MUX(_id, _offset, _shift, _width, _parents) \
	{ \
		.id = (_id), \
		.offset = (_offset), \
		.shift = (_shift), \
		.width = (_width), \
		.parent_ids = (_parents), \
		.num_parents = sizeof(_parents) / sizeof((_parents)[0]), \
	}

static const struct hi3519dv500_clk_mux hi3519dv500_mux_clks[] = {
	HI3519DV500_MUX(HI3519DV500_FMC_MUX, 0x3f40, 12, 3,
			hi3519dv500_fmc_mux_parents),
	HI3519DV500_MUX(HI3519DV500_MMC0_MUX, 0x34c0, 24, 3,
			hi3519dv500_mmc_mux_parents),
	HI3519DV500_MUX(HI3519DV500_MMC1_MUX, 0x35c0, 24, 3,
			hi3519dv500_mmc_mux_parents),
	HI3519DV500_MUX(HI3519DV500_MMC2_MUX, 0x36c0, 24, 3,
			hi3519dv500_mmc_mux_parents),
	HI3519DV500_MUX(HI3519DV500_UART0_MUX, 0x4180, 12, 2,
			hi3519dv500_uart_mux_parents),
	HI3519DV500_MUX(HI3519DV500_UART1_MUX, 0x4188, 12, 2,
			hi3519dv500_uart_mux_parents),
	HI3519DV500_MUX(HI3519DV500_UART2_MUX, 0x4190, 12, 2,
			hi3519dv500_uart_mux_parents),
	HI3519DV500_MUX(HI3519DV500_UART3_MUX, 0x4198, 12, 2,
			hi3519dv500_uart_mux_parents),
	HI3519DV500_MUX(HI3519DV500_UART4_MUX, 0x41a0, 12, 2,
			hi3519dv500_uart_mux_parents),
	HI3519DV500_MUX(HI3519DV500_UART5_MUX, 0x41a8, 12, 2,
			hi3519dv500_uart_mux_parents),
	HI3519DV500_MUX(HI3519DV500_I2C0_MUX, 0x4280, 12, 1,
			hi3519dv500_i2c_mux_parents),
	HI3519DV500_MUX(HI3519DV500_I2C1_MUX, 0x4288, 12, 1,
			hi3519dv500_i2c_mux_parents),
	HI3519DV500_MUX(HI3519DV500_I2C2_MUX, 0x4290, 12, 1,
			hi3519dv500_i2c_mux_parents),
	HI3519DV500_MUX(HI3519DV500_I2C3_MUX, 0x4298, 12, 1,
			hi3519dv500_i2c_mux_parents),
	HI3519DV500_MUX(HI3519DV500_I2C4_MUX, 0x42a0, 12, 1,
			hi3519dv500_i2c_mux_parents),
	HI3519DV500_MUX(HI3519DV500_I2C5_MUX, 0x42a8, 12, 1,
			hi3519dv500_i2c_mux_parents),
	HI3519DV500_MUX(HI3519DV500_I2C6_MUX, 0x42b0, 12, 1,
			hi3519dv500_i2c_mux_parents),
	HI3519DV500_MUX(HI3519DV500_I2C7_MUX, 0x42b8, 12, 1,
			hi3519dv500_i2c_mux_parents),
	HI3519DV500_MUX(HI3519DV500_PWM0_MUX, 0x4588, 12, 2,
			hi3519dv500_pwm_mux_parents),
	HI3519DV500_MUX(HI3519DV500_PWM1_MUX, 0x4590, 12, 2,
			hi3519dv500_pwm_mux_parents),
	HI3519DV500_MUX(HI3519DV500_PWM2_MUX, 0x4598, 12, 2,
			hi3519dv500_pwm_mux_parents),
};

#define HI3519DV500_GATE(_id, _offset, _bit, _parent) \
	{ \
		.id = (_id), \
		.offset = (_offset), \
		.bit = (_bit), \
		.parent_id = (_parent), \
	}

static const struct hi3519dv500_clk_gate hi3519dv500_gate_clks[] = {
	/* UART */
	HI3519DV500_GATE(HI3519DV500_UART0_CLK, 0x4180, 4, HI3519DV500_UART0_MUX),
	HI3519DV500_GATE(HI3519DV500_UART1_CLK, 0x4188, 4, HI3519DV500_UART1_MUX),
	HI3519DV500_GATE(HI3519DV500_UART2_CLK, 0x4190, 4, HI3519DV500_UART2_MUX),
	HI3519DV500_GATE(HI3519DV500_UART3_CLK, 0x4198, 4, HI3519DV500_UART3_MUX),
	HI3519DV500_GATE(HI3519DV500_UART4_CLK, 0x41a0, 4, HI3519DV500_UART4_MUX),
	HI3519DV500_GATE(HI3519DV500_UART5_CLK, 0x41a8, 4, HI3519DV500_UART5_MUX),
	/* I2C */
	HI3519DV500_GATE(HI3519DV500_I2C0_CLK, 0x4280, 4, HI3519DV500_I2C0_MUX),
	HI3519DV500_GATE(HI3519DV500_I2C1_CLK, 0x4288, 4, HI3519DV500_I2C1_MUX),
	HI3519DV500_GATE(HI3519DV500_I2C2_CLK, 0x4290, 4, HI3519DV500_I2C2_MUX),
	HI3519DV500_GATE(HI3519DV500_I2C3_CLK, 0x4298, 4, HI3519DV500_I2C3_MUX),
	HI3519DV500_GATE(HI3519DV500_I2C4_CLK, 0x42a0, 4, HI3519DV500_I2C4_MUX),
	HI3519DV500_GATE(HI3519DV500_I2C5_CLK, 0x42a8, 4, HI3519DV500_I2C5_MUX),
	HI3519DV500_GATE(HI3519DV500_I2C6_CLK, 0x42b0, 4, HI3519DV500_I2C6_MUX),
	HI3519DV500_GATE(HI3519DV500_I2C7_CLK, 0x42b8, 4, HI3519DV500_I2C7_MUX),
	/* SPI */
	HI3519DV500_GATE(HI3519DV500_SPI0_CLK, 0x4480, 4, HI3519DV500_FIXED_100M),
	HI3519DV500_GATE(HI3519DV500_SPI1_CLK, 0x4488, 4, HI3519DV500_FIXED_100M),
	HI3519DV500_GATE(HI3519DV500_SPI2_CLK, 0x4490, 4, HI3519DV500_FIXED_100M),
	HI3519DV500_GATE(HI3519DV500_SPI3_CLK, 0x4498, 4, HI3519DV500_FIXED_100M),
	/* FMC */
	HI3519DV500_GATE(HI3519DV500_FMC_CLK, 0x3f40, 4, HI3519DV500_FMC_MUX),
	/* eMMC/SD */
	HI3519DV500_GATE(HI3519DV500_MMC0_CLK, 0x34c0, 0, HI3519DV500_MMC0_MUX),
	HI3519DV500_GATE(HI3519DV500_MMC0_HCLK, 0x34c0, 1, 0),
	HI3519DV500_GATE(HI3519DV500_MMC1_CLK, 0x35c0, 0, HI3519DV500_MMC1_MUX),
	HI3519DV500_GATE(HI3519DV500_MMC1_HCLK, 0x35c0, 1, 0),
	HI3519DV500_GATE(HI3519DV500_MMC2_CLK, 0x36c0, 0, HI3519DV500_MMC2_MUX),
	HI3519DV500_GATE(HI3519DV500_MMC2_HCLK, 0x36c0, 1, 0),
	/* Ethernet */
	HI3519DV500_GATE(HI3519DV500_ETH_CLK, 0x37c4, 4, 0),
	HI3519DV500_GATE(HI3519DV500_ETH_MACIF_CLK, 0x37c0, 4, 0),
	HI3519DV500_GATE(HI3519DV500_ETH1_CLK, 0x3804, 4, 0),
	HI3519DV500_GATE(HI3519DV500_ETH1_MACIF_CLK, 0x3800, 4, 0),
	/* EDMAC */
	HI3519DV500_GATE(HI3519DV500_EDMAC_CLK, 0x2a80, 4, 0),
	HI3519DV500_GATE(HI3519DV500_EDMAC_AXICLK, 0x2a80, 5, 0),
	/* LSADC */
	HI3519DV500_GATE(HI3519DV500_LSADC_CLK, 0x46c0, 4, 0),
	/* PWM */
	HI3519DV500_GATE(HI3519DV500_PWM0_CLK, 0x4588, 4, HI3519DV500_PWM0_MUX),
	HI3519DV500_GATE(HI3519DV500_PWM1_CLK, 0x4590, 4, HI3519DV500_PWM1_MUX),
	HI3519DV500_GATE(HI3519DV500_PWM2_CLK, 0x4598, 4, HI3519DV500_PWM2_MUX),
};

static const struct hi3519dv500_clk_fixed *
hi3519dv500_find_fixed(u32 id)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(hi3519dv500_fixed_clks); i++) {
		if (hi3519dv500_fixed_clks[i].id == id)
			return &hi3519dv500_fixed_clks[i];
	}

	return NULL;
}

static const struct hi3519dv500_clk_mux *
hi3519dv500_find_mux(u32 id)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(hi3519dv500_mux_clks); i++) {
		if (hi3519dv500_mux_clks[i].id == id)
			return &hi3519dv500_mux_clks[i];
	}

	return NULL;
}

static const struct hi3519dv500_clk_gate *
hi3519dv500_find_gate(u32 id)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(hi3519dv500_gate_clks); i++) {
		if (hi3519dv500_gate_clks[i].id == id)
			return &hi3519dv500_gate_clks[i];
	}

	return NULL;
}

static ulong hi3519dv500_clk_get_rate_id(struct hi3519dv500_clk_priv *priv,
					 u32 id)
{
	const struct hi3519dv500_clk_fixed *fixed;
	const struct hi3519dv500_clk_mux *mux;
	const struct hi3519dv500_clk_gate *gate;
	u32 val, index;

	fixed = hi3519dv500_find_fixed(id);
	if (fixed)
		return fixed->rate;

	mux = hi3519dv500_find_mux(id);
	if (mux) {
		val = readl(priv->base + mux->offset);
		index = (val >> mux->shift) & (BIT(mux->width) - 1);
		if (index >= mux->num_parents)
			return -EINVAL;

		return hi3519dv500_clk_get_rate_id(priv,
						   mux->parent_ids[index]);
	}

	gate = hi3519dv500_find_gate(id);
	if (gate) {
		if (!gate->parent_id)
			return 0;

		return hi3519dv500_clk_get_rate_id(priv, gate->parent_id);
	}

	return -ENOENT;
}

static ulong hi3519dv500_clk_set_rate_id(struct hi3519dv500_clk_priv *priv,
					 u32 id, ulong rate)
{
	const struct hi3519dv500_clk_fixed *fixed;
	const struct hi3519dv500_clk_mux *mux;
	const struct hi3519dv500_clk_gate *gate;
	ulong best_rate = 0;
	bool found_le = false;
	int i, best_idx = -1;

	fixed = hi3519dv500_find_fixed(id);
	if (fixed)
		return rate == fixed->rate ? rate : -EINVAL;

	mux = hi3519dv500_find_mux(id);
	if (mux) {
		for (i = 0; i < mux->num_parents; i++) {
			ulong parent_rate;

			parent_rate = hi3519dv500_clk_get_rate_id(priv,
								  mux->parent_ids[i]);
			if ((long)parent_rate < 0)
				continue;

			if (parent_rate <= rate) {
				if (!found_le || parent_rate > best_rate) {
					best_idx = i;
					best_rate = parent_rate;
					found_le = true;
				}
			} else if (!found_le &&
				   (best_idx < 0 || parent_rate < best_rate)) {
				best_idx = i;
				best_rate = parent_rate;
			}
		}

		if (best_idx < 0)
			return -ENOENT;

		writel((readl(priv->base + mux->offset) &
			~((BIT(mux->width) - 1) << mux->shift)) |
		       ((u32)best_idx << mux->shift),
		       priv->base + mux->offset);

		return best_rate;
	}

	gate = hi3519dv500_find_gate(id);
	if (gate) {
		if (!gate->parent_id)
			return rate;

		return hi3519dv500_clk_set_rate_id(priv, gate->parent_id,
						   rate);
	}

	return -ENOENT;
}

static ulong hi3519dv500_clk_get_rate(struct clk *clk)
{
	struct hi3519dv500_clk_priv *priv = dev_get_priv(clk->dev);

	return hi3519dv500_clk_get_rate_id(priv, clk_get_id(clk));
}

static ulong hi3519dv500_clk_set_rate(struct clk *clk, ulong rate)
{
	struct hi3519dv500_clk_priv *priv = dev_get_priv(clk->dev);

	return hi3519dv500_clk_set_rate_id(priv, clk_get_id(clk), rate);
}

static int hi3519dv500_clk_set_parent(struct clk *clk, struct clk *parent)
{
	struct hi3519dv500_clk_priv *priv = dev_get_priv(clk->dev);
	const struct hi3519dv500_clk_mux *mux;
	u32 parent_id = clk_get_id(parent);
	u32 val, mask;
	int i;

	mux = hi3519dv500_find_mux(clk_get_id(clk));
	if (!mux)
		return -ENOENT;

	for (i = 0; i < mux->num_parents; i++) {
		if (mux->parent_ids[i] == parent_id)
			break;
	}
	if (i == mux->num_parents)
		return -EINVAL;

	mask = (BIT(mux->width) - 1) << mux->shift;
	val = readl(priv->base + mux->offset);
	val &= ~mask;
	val |= (u32)i << mux->shift;
	writel(val, priv->base + mux->offset);

	return 0;
}

static int hi3519dv500_clk_enable(struct clk *clk)
{
	struct hi3519dv500_clk_priv *priv = dev_get_priv(clk->dev);
	const struct hi3519dv500_clk_gate *gate;
	u32 val;

	gate = hi3519dv500_find_gate(clk_get_id(clk));
	if (!gate)
		return 0;

	val = readl(priv->base + gate->offset);
	val |= BIT(gate->bit);
	writel(val, priv->base + gate->offset);

	return 0;
}

static int hi3519dv500_clk_disable(struct clk *clk)
{
	struct hi3519dv500_clk_priv *priv = dev_get_priv(clk->dev);
	const struct hi3519dv500_clk_gate *gate;
	u32 val;

	gate = hi3519dv500_find_gate(clk_get_id(clk));
	if (!gate)
		return 0;

	val = readl(priv->base + gate->offset);
	val &= ~BIT(gate->bit);
	writel(val, priv->base + gate->offset);

	return 0;
}

static const struct clk_ops hi3519dv500_clk_ops = {
	.get_rate = hi3519dv500_clk_get_rate,
	.set_rate = hi3519dv500_clk_set_rate,
	.set_parent = hi3519dv500_clk_set_parent,
	.enable = hi3519dv500_clk_enable,
	.disable = hi3519dv500_clk_disable,
};

static int hi3519dv500_clk_probe(struct udevice *dev)
{
	struct hi3519dv500_clk_priv *priv = dev_get_priv(dev);
	const struct hi3519dv500_clk_gate *gate;
	u32 val;

	priv->base = dev_read_addr_ptr(dev);
	if (!priv->base)
		return -EINVAL;

	/*
	 * Keep UART0 on its 24 MHz root and ungated, matching the early
	 * console setup of the vendor loader so the PL011 driver can use it
	 * before relocation.
	 */
	hi3519dv500_clk_set_rate_id(priv, HI3519DV500_UART0_CLK, 24000000);
	gate = hi3519dv500_find_gate(HI3519DV500_UART0_CLK);
	val = readl(priv->base + gate->offset);
	val |= BIT(gate->bit);
	writel(val, priv->base + gate->offset);

	return 0;
}

static int hi3519dv500_clk_bind(struct udevice *dev)
{
	struct udevice *rst_dev;

	if (CONFIG_IS_ENABLED(RESET_HISILICON)) {
		int ret;

		/* The CRG also provides the peripheral reset lines */
		ret = device_bind_driver_to_node(dev, "hisilicon_reset",
						 "reset", dev_ofnode(dev),
						 &rst_dev);
		if (ret)
			debug("Warning: failed to bind reset controller\n");
	}

	return 0;
}

static const struct udevice_id hi3519dv500_clk_ids[] = {
	{ .compatible = "hisilicon,hi3519dv500-clock" },
	{ }
};

U_BOOT_DRIVER(hi3519dv500_clk) = {
	.name = "hi3519dv500_clk",
	.id = UCLASS_CLK,
	.of_match = hi3519dv500_clk_ids,
	.bind = hi3519dv500_clk_bind,
	.probe = hi3519dv500_clk_probe,
	.ops = &hi3519dv500_clk_ops,
	.priv_auto = sizeof(struct hi3519dv500_clk_priv),
	.flags = DM_FLAG_PRE_RELOC,
};
