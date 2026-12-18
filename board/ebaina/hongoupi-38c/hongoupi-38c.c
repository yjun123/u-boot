// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (c) 2026 Jun Yan <jerrysteve1101@gmail.com>
 */

#include <asm/arch/platform.h>
#include <init.h>
#include <stdio.h>

int checkboard(void)
{
	printf("Board: Ebaina HongouPI 38C (boot from %s)\n",
	       hi3519dv500_boot_media());

	return 0;
}

int board_init(void)
{
	return 0;
}
