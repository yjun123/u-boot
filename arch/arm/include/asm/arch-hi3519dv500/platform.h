/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Copyright (c) 2026 Jun Yan <jerrysteve1101@gmail.com>
 */

#ifndef __ASM_ARCH_HI3519DV500_PLATFORM_H
#define __ASM_ARCH_HI3519DV500_PLATFORM_H

#include <linux/sizes.h>

/* System control registers */
#define SYS_CTRL_REG_BASE		0x11020000
#define SYSSTAT_REG			(SYS_CTRL_REG_BASE + 0x0018)

#define SYSSTAT_BOOT_MODE_MASK		GENMASK(3, 2)
#define SYSSTAT_BOOT_MODE_SPI_NOR	0
#define SYSSTAT_BOOT_MODE_SPI_NAND	1
#define SYSSTAT_BOOT_MODE_NAND		2
#define SYSSTAT_BOOT_MODE_EMMC		3
#define SYSSTAT_BOOT_EMMC_8BIT		BIT(11)

/* Clock and reset generator */
#define CRG_REG_BASE			0x11010000

/* Inter-processor communication */
#define IPC_REG_BASE			0x1103e000
#define IPC_SET_REG			(IPC_REG_BASE + 0x0000)
#define IPC_CLEAR_REG			(IPC_REG_BASE + 0x0004)
#define IPC_STATUS_REG			(IPC_REG_BASE + 0x0008)
#define IPC_SHARE_REG_BASE		(IPC_REG_BASE + 0x0020)

#define IPC_SHARE_MAX_REG		16
#define IPC_DATA_BUF_SIZE		(IPC_SHARE_MAX_REG - 3)

/* DRAM */
#define HI3519DV500_DRAM_BASE		0x40000000
#define HI3519DV500_DRAM_SIZE		SZ_1G

const char *hi3519dv500_boot_media(void);

#endif /* __ASM_ARCH_HI3519DV500_PLATFORM_H */
