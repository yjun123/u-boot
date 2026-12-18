// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (c) 2026 Jun Yan <jerrysteve1101@gmail.com>
 *
 * HiSilicon Hi3519DV500 SoC support.
 */

#include <asm/arch/platform.h>
#include <asm/armv8/mmu.h>
#include <asm/global_data.h>
#include <asm/io.h>
#include <dm/ofnode.h>
#include <init.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/sizes.h>

DECLARE_GLOBAL_DATA_PTR;

static struct mm_region hi3519dv500_mem_map[] = {
	{
		.virt = 0x0UL,
		.phys = 0x0UL,
		.size = 0x40000000UL,
		.attrs = PTE_BLOCK_MEMTYPE(MT_DEVICE_NGNRNE) |
			 PTE_BLOCK_NON_SHARE |
			 PTE_BLOCK_PXN | PTE_BLOCK_UXN,
	}, {
		.virt = HI3519DV500_DRAM_BASE,
		.phys = HI3519DV500_DRAM_BASE,
		.size = HI3519DV500_DRAM_SIZE,
		.attrs = PTE_BLOCK_MEMTYPE(MT_NORMAL) |
			 PTE_BLOCK_INNER_SHARE,
	}, {
		/* List terminator */
		0,
	}
};

struct mm_region *mem_map = hi3519dv500_mem_map;

const char *hi3519dv500_boot_media(void)
{
	u32 stat = readl((void __iomem *)SYSSTAT_REG);

	switch ((stat & SYSSTAT_BOOT_MODE_MASK) >> 2) {
	case SYSSTAT_BOOT_MODE_SPI_NOR:
		return "SPI NOR";
	case SYSSTAT_BOOT_MODE_SPI_NAND:
		return "SPI NAND";
	case SYSSTAT_BOOT_MODE_NAND:
		return "NAND";
	case SYSSTAT_BOOT_MODE_EMMC:
		return "eMMC";
	default:
		return "unknown";
	}
}

int print_cpuinfo(void)
{
	printf("CPU:   HiSilicon Hi3519DV500\n");

	return 0;
}

static int hi3519dv500_memory_region(u64 *base, u64 *size)
{
	struct resource res;
	ofnode mem;
	int ret;

	mem = ofnode_path("/memory");
	if (!ofnode_valid(mem))
		return -EINVAL;

	ret = ofnode_read_resource(mem, 0, &res);
	if (ret)
		return ret;

	*base = res.start;
	*size = res.end - res.start + 1;

	return 0;
}

int dram_init(void)
{
	u64 base, size;
	int ret;

	ret = hi3519dv500_memory_region(&base, &size);
	if (ret)
		return ret;

	gd->ram_base = base;
	gd->ram_size = size;

	return 0;
}

int dram_init_banksize(void)
{
	u64 base, size;
	int ret;

	ret = hi3519dv500_memory_region(&base, &size);
	if (ret)
		return ret;

	gd->dram[0].start = base;
	gd->dram[0].size = size;

	return 0;
}
