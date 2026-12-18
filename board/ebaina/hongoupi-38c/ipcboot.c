// SPDX-License-Identifier: GPL-2.0+
/*
 * Copyright (c) 2026 Jun Yan <jerrysteve1101@gmail.com>
 *
 * Late BL31 handoff for the Hi3519DV500.
 *
 * The vendor boot chain keeps a small loader on CPU0 while U-Boot runs as
 * BL33 on CPU1 at EL1.  Only that loader can start BL31 at EL3, so BL31 is
 * brought up on demand through the shared mailbox and hands the kernel to
 * the non-secure world, which is how PSCI becomes available to Linux.
 */

#include <asm/arch/platform.h>
#include <asm/io.h>
#include <asm/u-boot-arm.h>
#include <command.h>
#include <cpu_func.h>
#include <env.h>
#include <linux/arm-smccc.h>
#include <linux/bitops.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/kernel.h>
#include <linux/libfdt.h>
#include <linux/string.h>
#include <stdio.h>
#include <time.h>
#include <vsprintf.h>

#define IPC_CMD_ACK			0xa0
#define IPC_CMD_START_BL31		0xa1
#define IPC_CMD_START_KERNEL		0xa3
#define IPC_CMD_NEED_BL31		0xb1
#define IPC_CMD_NEED_KERNEL		0xb3

#define IPC_NODE_CORE0			0
#define IPC_NODE_CORE1			1

#define IPC_XOR_REG			(IPC_SHARE_MAX_REG - 1)
#define IPC_WAIT_ACK_MS			1000

/* SMC used to power down the calling core before BL31 boots the kernel */
#define HI3519DV500_SIP_GSL_PWRDWN	0xc2fffa00

struct ipc_msg {
	u32 cmd;
	u32 len;
	u32 buf[IPC_DATA_BUF_SIZE];
	u32 xor;
};

static inline void ipc_write(u32 reg, u32 value)
{
	writel(value, (void __iomem *)(uintptr_t)(IPC_SHARE_REG_BASE + reg * 4));
}

static inline u32 ipc_read(u32 reg)
{
	return readl((void __iomem *)(uintptr_t)(IPC_SHARE_REG_BASE + reg * 4));
}

static void ipc_msg_clear(u32 node)
{
	writel(node, (void __iomem *)(uintptr_t)IPC_CLEAR_REG);
}

static int ipc_send(u32 node, const struct ipc_msg *msg)
{
	u32 i, xor = 0;

	if (msg->len > IPC_DATA_BUF_SIZE)
		return -EINVAL;

	ipc_write(0, msg->cmd);
	xor ^= msg->cmd;
	ipc_write(1, msg->len);
	xor ^= msg->len;

	for (i = 0; i < msg->len; i++) {
		ipc_write(2 + i, msg->buf[i]);
		xor ^= msg->buf[i];
	}

	ipc_write(IPC_XOR_REG, xor);
	writel(node, (void __iomem *)(uintptr_t)IPC_SET_REG);

	return 0;
}

static int ipc_recv(u32 node, struct ipc_msg *msg)
{
	u32 i, xor = 0;

	if (!(readl((void __iomem *)(uintptr_t)IPC_STATUS_REG) & BIT(node)))
		return -EAGAIN;

	msg->cmd = ipc_read(0);
	xor ^= msg->cmd;
	msg->len = ipc_read(1);
	xor ^= msg->len;

	if (msg->len > IPC_DATA_BUF_SIZE) {
		ipc_msg_clear(node);
		return -EINVAL;
	}

	for (i = 0; i < msg->len; i++) {
		msg->buf[i] = ipc_read(2 + i);
		xor ^= msg->buf[i];
	}

	msg->xor = ipc_read(IPC_XOR_REG);
	ipc_msg_clear(node);

	if (msg->xor != xor)
		return -EINVAL;

	return 0;
}

static int ipc_wait_ack(void)
{
	unsigned long start = get_timer(0);
	struct ipc_msg msg;
	int ret;

	do {
		ret = ipc_recv(IPC_NODE_CORE1, &msg);
		if (!ret) {
			if (msg.cmd == IPC_CMD_ACK)
				return 0;
			if (msg.cmd == IPC_CMD_NEED_BL31 ||
			    msg.cmd == IPC_CMD_NEED_KERNEL)
				return -EIO;
		}

		udelay(10);
	} while (get_timer(start) < IPC_WAIT_ACK_MS);

	return -ETIMEDOUT;
}

static int ipc_send_and_wait(u32 cmd, const u32 *buf, u32 len)
{
	struct ipc_msg msg = { .cmd = cmd, .len = len };
	int ret;

	memcpy(msg.buf, buf, len * sizeof(*buf));

	ret = ipc_send(IPC_NODE_CORE0, &msg);
	if (ret)
		return ret;

	return ipc_wait_ack();
}

static int do_start_bl31(ulong addr)
{
	u32 buf[2] = { (u32)(addr >> 32), (u32)addr };
	int ret;

	ret = ipc_send_and_wait(IPC_CMD_START_BL31, buf, ARRAY_SIZE(buf));
	if (ret) {
		printf("Failed to start BL31 (err=%d)\n", ret);
		return CMD_RET_FAILURE;
	}

	return CMD_RET_SUCCESS;
}

static int do_start_kernel(ulong kernel, ulong fdt)
{
	u32 buf[4] = { (u32)(kernel >> 32), (u32)kernel,
		       (u32)(fdt >> 32), (u32)fdt };
	struct arm_smccc_res res;
	void *blob = (void *)fdt;
	const char *bootargs;
	int offs, ret;

	if (fdt_check_header(blob)) {
		printf("Invalid device tree at %#lx\n", fdt);
		return CMD_RET_FAILURE;
	}

	bootargs = env_get("bootargs");
	if (bootargs) {
		offs = fdt_path_offset(blob, "/chosen");
		if (offs < 0) {
			printf("No /chosen node in the device tree\n");
			return CMD_RET_FAILURE;
		}

		ret = fdt_setprop(blob, offs, "bootargs", bootargs,
				  strlen(bootargs) + 1);
		if (ret) {
			printf("Failed to update bootargs (err=%d)\n", ret);
			return CMD_RET_FAILURE;
		}
	}

	ret = ipc_send_and_wait(IPC_CMD_START_KERNEL, buf, ARRAY_SIZE(buf));
	if (ret) {
		printf("Failed to hand the kernel to BL31 (err=%d)\n", ret);
		return CMD_RET_FAILURE;
	}

	cleanup_before_linux();
	arm_smccc_smc(HI3519DV500_SIP_GSL_PWRDWN, 0, 0, 0, 0, 0, 0, 0, &res);

	/* The calling core is supposed to be powered off by now */
	printf("Failed to power down the boot core\n");

	return CMD_RET_FAILURE;
}

static int do_ipcboot(struct cmd_tbl *cmdtp, int flag, int argc,
		      char *const argv[])
{
	if (argc < 2)
		return CMD_RET_USAGE;

	if (!strcmp(argv[1], "bl31") && argc == 3)
		return do_start_bl31(hextoul(argv[2], NULL));

	if (!strcmp(argv[1], "kernel") && argc == 4)
		return do_start_kernel(hextoul(argv[2], NULL),
				       hextoul(argv[3], NULL));

	return CMD_RET_USAGE;
}

U_BOOT_CMD(ipcboot, 4, 0, do_ipcboot,
	   "boot images through the Hi3519DV500 late BL31 handoff",
	   "bl31 <addr>\n"
	   "    - have the loader start BL31 at <addr>\n"
	   "ipcboot kernel <kernel> <fdt>\n"
	   "    - hand the kernel and device tree to BL31 and power off");
