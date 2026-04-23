.. SPDX-License-Identifier: GPL-2.0+

U-Boot for Rokid Mini RP105 (A113X)
===================================

Rokid Mini RP105 is a smart speaker (voice remote control) by Rokid
(Lingban), featuring the following specifications:
 - Amlogic A113X (ARM Cortex-A53) quad-core up to 1.5GHz
 - No video output interface
 - 256 MB DDR3 RAM
 - 512 MB NAND Flash
 - 1 x USB Type-C port(USB 2.0)
 - WiFi / Bluetooth: AMPAK AP6212 (Broadcom BCM43430A1),supporting
   IEEE 802.11b/g/n, Bluetooth 4.0
 - 12-channel circular RGB LED plus a central RGB LED
 - 8 capacitive touch zones
 - 4-microphone array
 - Built-in single speaker
 - 3.5mm line-out interface

U-Boot Compilation
------------------

.. code-block:: bash

    $ export CROSS_COMPILE=aarch64-none-elf-
    $ make rokid_mini_rp105_defconfig
    $ make

U-Boot Signing with Pre-Built FIP repo
--------------------------------------

.. code-block:: bash

    $ git clone https://github.com/LibreELEC/amlogic-boot-fip --depth=1
    $ cd amlogic-boot-fip
    $ mkdir my-output-dir
    $ ./build-fip.sh rokid-mini-rp105 /path/to/u-boot/u-boot.bin my-output-dir

The device has no eMMC support and no SD card interface. 
It can be flashed to NAND and booted via aml-update.

.. code-block:: bash

    $ DEV=/dev/boot_device
    $ aml-update partition bootloader fip/u-boot.bin

Booting from NAND
-----------------

The default environment splits the NAND into three MTD partitions::

    bootloader 0x000000 2 MiB
    boot       0x200000 64 MiB
    rootfs     0x4200000 446 MiB

The first distro boot target is ``ubifs0``. It attaches UBI to the ``boot``
MTD partition, mounts the dynamic UBI volume ``boot`` as UBIFS and scans
``/extlinux/extlinux.conf`` (or ``/boot/extlinux/extlinux.conf``).

The UBI/UBIFS image must contain the boot files and an extlinux configuration,
for example::

    /extlinux/extlinux.conf
    /Image
    /meson-axg-rokid-mini-rp105.dtb

A minimal ``extlinux.conf``:

.. code-block:: none

    default linux
    label linux
        kernel /Image
        fdt /meson-axg-rokid-mini-rp105.dtb
        append console=ttyAML0,115200

The image can be generated with ``mkfs.ubifs`` and ``ubinize``. For 2 KiB
NAND pages and 128 KiB erase blocks, a suitable ``ubinize.cfg`` is:

.. code-block:: none

    [boot]
    mode=ubi
    image=ubifs.img
    vol_id=0
    vol_type=dynamic
    vol_name=boot
    vol_size=60MiB

For example::

    mkfs.ubifs -r boot-rootfs -m 2048 -e 126976 -c 512 -o ubifs.img
    ubinize -o ubi.img -m 2048 -p 128KiB ubinize.cfg

Write ``ubi.img`` to the raw ``boot`` MTD partition, for example from U-Boot
using ``mtd write`` after loading it. This creates the UBI layout and the
``boot`` volume. When the UBI device is already attached and the ``boot``
volume exists, ``ubifs.img`` can instead be written to that volume with
``ubiupdatevol /dev/ubi0_0 ubifs.img`` (or U-Boot's ``ubi write``).
