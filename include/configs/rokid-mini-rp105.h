/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * Configuration for Rokid Mini RP105
 */

#ifndef __CONFIG_ROKID_MINI_RP105_H
#define __CONFIG_ROKID_MINI_RP105_H

#define BOOT_TARGET_DEVICES(func) \
	func(UBIFS, ubifs, 0, boot, boot) \
	func(ROMUSB, romusb, na) \
	func(USB_DFU, usbdfu, na) \
	BOOT_TARGET_DEVICES_USB(func) \
	BOOT_TARGET_PXE(func) \
	BOOT_TARGET_DHCP(func)

#include <configs/meson64.h>

#endif /* __CONFIG_ROKID_MINI_RP105_H */
