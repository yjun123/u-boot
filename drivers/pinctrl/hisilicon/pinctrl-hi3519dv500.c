// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (c) 2026 Jun Yan <jerrysteve1101@gmail.com>
 *
 * Pin controller driver for the HiSilicon Hi3519DV500 SoC.
 *
 * The SoC has four IO configuration windows.  Each pad has one 32-bit
 * register in its window:
 *
 *   bits 3:0   function select
 *   bits 7:4   drive strength
 *   bits 9:8   pull up/down
 *   bit  10    slew rate
 *
 * Board device trees describe pin groups with the "pinmux" property, where
 * every entry encodes the pad register offset and the function number using
 * HI3519DV500_PINMUX(offset, func), and optionally tune the pads with the
 * standard bias-pull-* and drive-strength properties.
 */

#include <dm.h>
#include <dm/device_compat.h>
#include <dm/pinctrl.h>
#include <linux/bitfield.h>
#include <linux/bitops.h>
#include <linux/errno.h>
#include <linux/io.h>
#include <linux/libfdt.h>

#define HI3519DV500_FUNC_MASK		GENMASK(3, 0)
#define HI3519DV500_DRV_MASK		GENMASK(7, 4)
#define HI3519DV500_PULL_MASK		GENMASK(9, 8)
#define HI3519DV500_SLEW_SLOW		BIT(10)

/* Pull field values, encoding depends on the IO domain */
#define HI3519DV500_PULL_COMBO_DOWN	0x1
#define HI3519DV500_PULL_COMBO_UP	0x3
#define HI3519DV500_PULL_SPLIT_DOWN	0x2
#define HI3519DV500_PULL_SPLIT_UP	0x1

#define HI3519DV500_PINMUX_OFFSET(x)	((x) & 0xffff)
#define HI3519DV500_PINMUX_FUNC(x)	(((x) >> 16) & 0xf)

enum hi3519dv500_io_type {
	HI3519DV500_IO_EMMC,
	HI3519DV500_IO_2,
	HI3519DV500_IO_6,
	HI3519DV500_IO_7_1,
	HI3519DV500_IO_7_2,
};

struct hi3519dv500_pin {
	u16 offset;
	u8 io_type;
};

struct hi3519dv500_pinctrl_data {
	const struct hi3519dv500_pin *pins;
	unsigned int npins;
};

struct hi3519dv500_io_cap {
	bool has_pull;
	bool combo_pull;
	bool has_slew;
	u8 drv_max;
};

static const struct hi3519dv500_io_cap hi3519dv500_io_caps[] = {
	[HI3519DV500_IO_EMMC]	= { true,  true,  true,  15 },
	[HI3519DV500_IO_2]	= { true,  false, true,   3 },
	[HI3519DV500_IO_6]	= { true,  true,  true,   7 },
	[HI3519DV500_IO_7_1]	= { false, false, false, 3 },
	[HI3519DV500_IO_7_2]	= { false, false, false, 1 },
};

static const struct hi3519dv500_pin hi3519dv500_ioconfig0_pins[] = {
	{ 0x000, HI3519DV500_IO_2 },
	{ 0x004, HI3519DV500_IO_6 },
	{ 0x008, HI3519DV500_IO_2 },
	{ 0x00c, HI3519DV500_IO_6 },
	{ 0x010, HI3519DV500_IO_6 },
	{ 0x014, HI3519DV500_IO_2 },
	{ 0x018, HI3519DV500_IO_2 },
	{ 0x01c, HI3519DV500_IO_2 },
	{ 0x020, HI3519DV500_IO_2 },
	{ 0x024, HI3519DV500_IO_EMMC },
	{ 0x028, HI3519DV500_IO_EMMC },
	{ 0x02c, HI3519DV500_IO_EMMC },
	{ 0x030, HI3519DV500_IO_EMMC },
	{ 0x034, HI3519DV500_IO_EMMC },
	{ 0x038, HI3519DV500_IO_EMMC },
	{ 0x03c, HI3519DV500_IO_EMMC },
	{ 0x040, HI3519DV500_IO_EMMC },
	{ 0x044, HI3519DV500_IO_EMMC },
	{ 0x048, HI3519DV500_IO_EMMC },
	{ 0x04c, HI3519DV500_IO_EMMC },
	{ 0x050, HI3519DV500_IO_EMMC },
	{ 0x054, HI3519DV500_IO_EMMC },
	{ 0x058, HI3519DV500_IO_2 },
};

static const struct hi3519dv500_pin hi3519dv500_ioconfig1_pins[] = {
	{ 0x000, HI3519DV500_IO_EMMC },
	{ 0x004, HI3519DV500_IO_2 },
	{ 0x008, HI3519DV500_IO_2 },
	{ 0x00c, HI3519DV500_IO_2 },
	{ 0x010, HI3519DV500_IO_2 },
	{ 0x014, HI3519DV500_IO_2 },
	{ 0x018, HI3519DV500_IO_2 },
	{ 0x01c, HI3519DV500_IO_2 },
	{ 0x020, HI3519DV500_IO_2 },
	{ 0x024, HI3519DV500_IO_2 },
	{ 0x028, HI3519DV500_IO_6 },
	{ 0x02c, HI3519DV500_IO_6 },
	{ 0x030, HI3519DV500_IO_6 },
	{ 0x034, HI3519DV500_IO_6 },
	{ 0x038, HI3519DV500_IO_6 },
	{ 0x03c, HI3519DV500_IO_6 },
	{ 0x040, HI3519DV500_IO_6 },
	{ 0x044, HI3519DV500_IO_6 },
	{ 0x048, HI3519DV500_IO_6 },
	{ 0x04c, HI3519DV500_IO_6 },
	{ 0x050, HI3519DV500_IO_6 },
	{ 0x054, HI3519DV500_IO_6 },
	{ 0x058, HI3519DV500_IO_2 },
	{ 0x05c, HI3519DV500_IO_2 },
	{ 0x060, HI3519DV500_IO_EMMC },
	{ 0x064, HI3519DV500_IO_2 },
	{ 0x068, HI3519DV500_IO_EMMC },
	{ 0x06c, HI3519DV500_IO_6 },
	{ 0x070, HI3519DV500_IO_EMMC },
	{ 0x074, HI3519DV500_IO_2 },
	{ 0x078, HI3519DV500_IO_7_1 },
	{ 0x07c, HI3519DV500_IO_7_1 },
	{ 0x080, HI3519DV500_IO_7_1 },
	{ 0x084, HI3519DV500_IO_7_1 },
	{ 0x088, HI3519DV500_IO_7_1 },
	{ 0x08c, HI3519DV500_IO_7_1 },
	{ 0x090, HI3519DV500_IO_7_1 },
	{ 0x094, HI3519DV500_IO_7_1 },
	{ 0x098, HI3519DV500_IO_7_1 },
	{ 0x09c, HI3519DV500_IO_7_1 },
	{ 0x0a0, HI3519DV500_IO_EMMC },
	{ 0x0a4, HI3519DV500_IO_EMMC },
	{ 0x0a8, HI3519DV500_IO_EMMC },
	{ 0x0ac, HI3519DV500_IO_EMMC },
	{ 0x0b0, HI3519DV500_IO_EMMC },
	{ 0x0b4, HI3519DV500_IO_EMMC },
	{ 0x0b8, HI3519DV500_IO_EMMC },
	{ 0x0bc, HI3519DV500_IO_EMMC },
	{ 0x0c0, HI3519DV500_IO_EMMC },
	{ 0x0c4, HI3519DV500_IO_EMMC },
	{ 0x0c8, HI3519DV500_IO_EMMC },
	{ 0x0cc, HI3519DV500_IO_EMMC },
	{ 0x0d0, HI3519DV500_IO_2 },
	{ 0x0d4, HI3519DV500_IO_2 },
	{ 0x0d8, HI3519DV500_IO_EMMC },
	{ 0x0dc, HI3519DV500_IO_2 },
	{ 0x0e0, HI3519DV500_IO_2 },
	{ 0x0e4, HI3519DV500_IO_2 },
};

static const struct hi3519dv500_pin hi3519dv500_ioconfig2_pins[] = {
	{ 0x000, HI3519DV500_IO_2 },
	{ 0x004, HI3519DV500_IO_2 },
	{ 0x008, HI3519DV500_IO_2 },
	{ 0x00c, HI3519DV500_IO_2 },
	{ 0x010, HI3519DV500_IO_2 },
	{ 0x014, HI3519DV500_IO_2 },
	{ 0x018, HI3519DV500_IO_2 },
	{ 0x01c, HI3519DV500_IO_6 },
	{ 0x020, HI3519DV500_IO_2 },
	{ 0x024, HI3519DV500_IO_6 },
	{ 0x028, HI3519DV500_IO_6 },
	{ 0x02c, HI3519DV500_IO_6 },
	{ 0x030, HI3519DV500_IO_6 },
	{ 0x034, HI3519DV500_IO_EMMC },
	{ 0x038, HI3519DV500_IO_6 },
	{ 0x03c, HI3519DV500_IO_6 },
	{ 0x040, HI3519DV500_IO_6 },
	{ 0x044, HI3519DV500_IO_EMMC },
	{ 0x048, HI3519DV500_IO_7_2 },
	{ 0x04c, HI3519DV500_IO_7_2 },
	{ 0x050, HI3519DV500_IO_7_2 },
	{ 0x054, HI3519DV500_IO_7_2 },
	{ 0x058, HI3519DV500_IO_7_2 },
	{ 0x05c, HI3519DV500_IO_7_2 },
	{ 0x060, HI3519DV500_IO_7_2 },
	{ 0x064, HI3519DV500_IO_7_2 },
	{ 0x068, HI3519DV500_IO_7_2 },
	{ 0x06c, HI3519DV500_IO_7_2 },
	{ 0x070, HI3519DV500_IO_7_2 },
	{ 0x074, HI3519DV500_IO_7_2 },
	{ 0x078, HI3519DV500_IO_7_2 },
	{ 0x07c, HI3519DV500_IO_7_2 },
	{ 0x080, HI3519DV500_IO_7_2 },
	{ 0x084, HI3519DV500_IO_7_2 },
	{ 0x088, HI3519DV500_IO_7_2 },
	{ 0x08c, HI3519DV500_IO_7_2 },
	{ 0x090, HI3519DV500_IO_7_2 },
	{ 0x094, HI3519DV500_IO_7_2 },
	{ 0x098, HI3519DV500_IO_7_2 },
	{ 0x09c, HI3519DV500_IO_7_2 },
	{ 0x0a0, HI3519DV500_IO_7_2 },
	{ 0x0a4, HI3519DV500_IO_7_2 },
};

static const struct hi3519dv500_pin hi3519dv500_ioconfig3_pins[] = {
	{ 0x200, HI3519DV500_IO_2 },
	{ 0x204, HI3519DV500_IO_2 },
	{ 0x208, HI3519DV500_IO_2 },
	{ 0x20c, HI3519DV500_IO_2 },
	{ 0x210, HI3519DV500_IO_2 },
	{ 0x214, HI3519DV500_IO_2 },
	{ 0x218, HI3519DV500_IO_2 },
	{ 0x21c, HI3519DV500_IO_2 },
};

static const struct hi3519dv500_pinctrl_data hi3519dv500_ioconfig0_data = {
	.pins = hi3519dv500_ioconfig0_pins,
	.npins = ARRAY_SIZE(hi3519dv500_ioconfig0_pins),
};

static const struct hi3519dv500_pinctrl_data hi3519dv500_ioconfig1_data = {
	.pins = hi3519dv500_ioconfig1_pins,
	.npins = ARRAY_SIZE(hi3519dv500_ioconfig1_pins),
};

static const struct hi3519dv500_pinctrl_data hi3519dv500_ioconfig2_data = {
	.pins = hi3519dv500_ioconfig2_pins,
	.npins = ARRAY_SIZE(hi3519dv500_ioconfig2_pins),
};

static const struct hi3519dv500_pinctrl_data hi3519dv500_ioconfig3_data = {
	.pins = hi3519dv500_ioconfig3_pins,
	.npins = ARRAY_SIZE(hi3519dv500_ioconfig3_pins),
};

struct hi3519dv500_pinctrl_priv {
	void __iomem *base;
	const struct hi3519dv500_pinctrl_data *data;
};

static const struct hi3519dv500_pin *
hi3519dv500_find_pin(const struct hi3519dv500_pinctrl_data *data, u16 offset)
{
	unsigned int i;

	for (i = 0; i < data->npins; i++) {
		if (data->pins[i].offset == offset)
			return &data->pins[i];
	}

	return NULL;
}

static int hi3519dv500_pinctrl_set_state(struct udevice *dev,
					 struct udevice *config)
{
	struct hi3519dv500_pinctrl_priv *priv = dev_get_priv(dev);
	const struct hi3519dv500_pinctrl_data *data = priv->data;
	const u32 *pinmux;
	u32 val, func, offset, arg;
	int len, i, npins;
	bool pull_up = false, pull_down = false, bias_disable = false;
	bool have_drive = false;
	u32 drive = 0;

	pinmux = dev_read_prop(config, "pinmux", &len);
	if (!pinmux || len <= 0 || len % sizeof(u32))
		return -EINVAL;

	npins = len / sizeof(u32);
	pull_up = dev_read_bool(config, "bias-pull-up");
	pull_down = dev_read_bool(config, "bias-pull-down");
	bias_disable = dev_read_bool(config, "bias-disable");
	have_drive = !dev_read_u32(config, "drive-strength", &drive);

	for (i = 0; i < npins; i++) {
		const struct hi3519dv500_pin *pin;
		const struct hi3519dv500_io_cap *cap;

		val = fdt32_to_cpu(pinmux[i]);
		offset = HI3519DV500_PINMUX_OFFSET(val);
		func = HI3519DV500_PINMUX_FUNC(val);

		pin = hi3519dv500_find_pin(data, offset);
		if (!pin)
			return -EINVAL;

		cap = &hi3519dv500_io_caps[pin->io_type];
		val = readl(priv->base + offset);
		val &= ~HI3519DV500_FUNC_MASK;
		val |= FIELD_PREP(HI3519DV500_FUNC_MASK, func);

		if (have_drive) {
			if (drive > cap->drv_max)
				return -EINVAL;
			val &= ~HI3519DV500_DRV_MASK;
			val |= FIELD_PREP(HI3519DV500_DRV_MASK, drive);
		}

		if (cap->has_pull) {
			if (bias_disable) {
				val &= ~HI3519DV500_PULL_MASK;
			} else if (pull_up) {
				arg = cap->combo_pull ?
				      HI3519DV500_PULL_COMBO_UP :
				      HI3519DV500_PULL_SPLIT_UP;
				val &= ~HI3519DV500_PULL_MASK;
				val |= FIELD_PREP(HI3519DV500_PULL_MASK, arg);
			} else if (pull_down) {
				arg = cap->combo_pull ?
				      HI3519DV500_PULL_COMBO_DOWN :
				      HI3519DV500_PULL_SPLIT_DOWN;
				val &= ~HI3519DV500_PULL_MASK;
				val |= FIELD_PREP(HI3519DV500_PULL_MASK, arg);
			}
		}

		writel(val, priv->base + offset);
	}

	return 0;
}

static int hi3519dv500_pinctrl_probe(struct udevice *dev)
{
	struct hi3519dv500_pinctrl_priv *priv = dev_get_priv(dev);

	priv->base = dev_read_addr_ptr(dev);
	if (!priv->base)
		return -EINVAL;

	priv->data = (const struct hi3519dv500_pinctrl_data *)
		     dev_get_driver_data(dev);
	if (!priv->data)
		return -EINVAL;

	return 0;
}

static const struct pinctrl_ops hi3519dv500_pinctrl_ops = {
	.set_state = hi3519dv500_pinctrl_set_state,
};

static const struct udevice_id hi3519dv500_pinctrl_ids[] = {
	{ .compatible = "hisilicon,hi3519dv500-ioconfig0",
	  .data = (ulong)&hi3519dv500_ioconfig0_data },
	{ .compatible = "hisilicon,hi3519dv500-ioconfig1",
	  .data = (ulong)&hi3519dv500_ioconfig1_data },
	{ .compatible = "hisilicon,hi3519dv500-ioconfig2",
	  .data = (ulong)&hi3519dv500_ioconfig2_data },
	{ .compatible = "hisilicon,hi3519dv500-ioconfig3",
	  .data = (ulong)&hi3519dv500_ioconfig3_data },
	{ }
};

U_BOOT_DRIVER(hi3519dv500_pinctrl) = {
	.name = "hi3519dv500_pinctrl",
	.id = UCLASS_PINCTRL,
	.of_match = hi3519dv500_pinctrl_ids,
	.ops = &hi3519dv500_pinctrl_ops,
	.probe = hi3519dv500_pinctrl_probe,
	.priv_auto = sizeof(struct hi3519dv500_pinctrl_priv),
	.flags = DM_FLAG_PRE_RELOC,
};
