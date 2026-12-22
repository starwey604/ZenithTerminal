#!/usr/bin/env python3
"""Inspect the built firmware and ext4 contents without mounting or flashing it."""

import argparse
import filecmp
import json
from pathlib import Path
import re
import struct
import sys
import subprocess
import tempfile


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def check_boot_fit(image, tmp):
    def prop(blob, node, name, fmt='s'):
        return subprocess.check_output(
            ['fdtget', '-t', fmt, blob, node, name], text=True).strip()

    # mk-fitimage.sh uses mkimage -E -p: the selected DTB is external data
    # at an absolute position, not an inline property or a sibling .dtb.
    conf = prop(image, '/configurations', 'default')
    node = '/images/' + prop(image, f'/configurations/{conf}', 'fdt')
    offset = int(prop(image, node, 'data-position', 'u'))
    size = int(prop(image, node, 'data-size', 'u'))
    dtb = tmp / 'boot.dtb'
    with image.open('rb') as src:
        src.seek(offset)
        dtb.write_bytes(src.read(size))
    spi = '/spi@fe640000'
    require(prop(dtb, spi, 'status') == 'okay' and
            prop(dtb, f'{spi}/can@0', 'compatible') == 'microchip,mcp25625',
            'boot FIT does not enable the Zero3EHat MCP25625 on SPI3 CS0')
    args = prop(dtb, '/chosen', 'bootargs')
    for arg in ('console=ttyFIQ0', 'root=PARTUUID=614e0000-0000',
                'isolcpus=3', 'nohz_full=3', 'rcu_nocbs=3'):
        require(arg in args.split(), f'boot FIT missing kernel argument: {arg}')
    return args


def check(sdk, expected_client=None, expected_ctrl_cli=None):
    firmware = sdk / "output/firmware"
    br = sdk / "buildroot/output/rockchip_rk3566_zenith"
    config = (br / ".config").read_text().splitlines()
    for setting in (
        'BR2_TARGET_GENERIC_HOSTNAME="zenith-zero3e"',
        'BR2_TARGET_ENABLE_ROOT_LOGIN=y', 'BR2_TARGET_GENERIC_ROOT_PASSWD=""',
        'BR2_TARGET_SERIAL_SHELL_SH=y',
        'BR2_TOOLCHAIN_BUILDROOT_GLIBC=y', 'BR2_TOOLCHAIN_BUILDROOT_CXX=y',
        'BR2_PACKAGE_DROPBEAR=y', 'BR2_PACKAGE_LIBDRM=y',
        'BR2_PACKAGE_CAN_UTILS=y', 'BR2_PACKAGE_IPROUTE2=y',
        'BR2_PACKAGE_ROCKCHIP_MPP=y', 'BR2_PACKAGE_ROCKCHIP_MPP_TESTS=y',
    ):
        require(setting in config, f"missing config: {setting}")
    for package in ('WESTON', 'CHROMIUM_WAYLAND', 'QT5', 'WPA_SUPPLICANT',
                    'DHCPCD', 'NETWORK_MANAGER', 'PULSEAUDIO', 'ANDROID_ADBD'):
        require(f"BR2_PACKAGE_{package}=y" not in config, f"unexpected package: {package}")
    for fs in ('CPIO', 'SQUASHFS', 'TAR'):
        require(f"BR2_TARGET_ROOTFS_{fs}=y" not in config, f"unexpected rootfs: {fs}")

    names = ('MiniLoaderAll.bin', 'uboot.img', 'boot.img', 'recovery.img',
             'rootfs.img', 'oem.img', 'userdata.img', 'misc.img', 'update.img')
    sizes = {}
    for name in names:
        path = firmware / name
        require(path.is_file() and path.stat().st_size > 0, f"missing firmware: {path}")
        sizes[name] = path.stat().st_size
    for name in ('boot.img', 'recovery.img'):
        with (firmware / name).open('rb') as src:
            require(src.read(4) == b'\xd0\x0d\xfe\xed', f"not a FIT image: {name}")
    with (firmware / 'update.img').open('rb') as src:
        require(src.read(4) == b'RKFW', 'not a Rockchip update package')
    require('TYPE: GPT' in (firmware / 'parameter.txt').read_text(), 'missing GPT layout')

    image = firmware / 'rootfs.img'

    def debugfs(command):
        result = subprocess.run(['debugfs', '-R', command, str(image)],
                                text=True, capture_output=True, check=True)
        require('File not found' not in result.stderr, result.stderr.strip())
        return result.stdout

    # Inspect the deliverable, not just the SDK's symlink farm beside it.
    pack = sdk / "tools/linux/Linux_Pack_Firmware/rockdev"
    with tempfile.TemporaryDirectory(prefix="zt-update-") as tmp:
        unpacked = Path(tmp)
        subprocess.run([pack / "rkImageMaker", "-unpack", firmware / "update.img", tmp], check=True)
        subprocess.run([pack / "afptool", "-unpack", unpacked / "firmware.img", tmp], check=True)
        for partition in ("boot.img", "rootfs.img", "recovery.img"):
            require(filecmp.cmp(unpacked / partition, firmware / partition, shallow=False),
                    f"update.img does not contain the current {partition}")
        bootargs = check_boot_fit(unpacked / 'boot.img', unpacked)

    interfaces = debugfs('cat /etc/network/interfaces')
    require('address 192.168.77.3' in interfaces, 'wrong board IP in ext4 image')
    require('netmask 255.255.255.0' in interfaces, 'wrong network mask')
    require('iface eth0 inet static' in interfaces, 'eth0 is not static')
    require(not any(line.strip().startswith(('gateway ', 'dns-nameservers '))
                    for line in interfaces.splitlines()), 'unexpected gateway or DNS')
    require(debugfs('cat /etc/hostname').strip() == 'zenith-zero3e', 'wrong hostname')
    require('DROPBEAR_ARGS="-B"' in debugfs('cat /etc/default/dropbear'),
            'development SSH must permit blank-password/none authentication')
    require(debugfs('cat /etc/shadow').startswith('root::'),
            'development root account must have an empty password')
    require('start-stop-daemon' in debugfs('cat /etc/init.d/S50dropbear'),
            'missing SSH startup service')
    require('::respawn:-/bin/sh' in debugfs('cat /etc/inittab'), 'missing serial shell')
    init = debugfs('ls -p /etc/init.d')
    for forbidden in ('weston', 'chromium', 'async-commit', 'usbdevice', 'dhcpcd'):
        require(forbidden not in init, f"unexpected startup service: {forbidden}")
    for binary in ('/usr/sbin/dropbear', '/usr/bin/modetest', '/usr/bin/mpi_dec_test'):
        require('Type: regular' in debugfs(f'stat {binary}'), f"missing binary: {binary}")
    # Verify a binary from the actual filesystem image, not just target/.
    with tempfile.TemporaryDirectory(prefix='zt-rootfs-check-') as tmp:
        binary = Path(tmp) / 'dropbear'
        debugfs(f'dump /usr/sbin/dropbear {binary}')
        header = binary.read_bytes()[:20]
        require(header[:4] == b'\x7fELF' and struct.unpack('<H', header[18:20])[0] == 183,
                'rootfs SSH server is not AArch64 ELF')
        root = Path(tmp)
        client = root / "ZenithTerminal"
        service = "/etc/init.d/S20zenith-terminal"
        can_service = "/etc/init.d/S19can0"
        for path in ("/usr/bin/ZenithTerminal", "/usr/bin/zenith_ctrl_cli", "/usr/bin/candump",
                     can_service, service, "/etc/init.d/S10udev", "/etc/init.d/S40network"):
            require(re.search(r"Type: regular\s+Mode:\s+0755\b", debugfs(f"stat {path}")),
                    f"missing or non-executable: {path}")
        require("::sysinit:/etc/init.d/rcS" in debugfs("cat /etc/inittab") and
                "S??*" in debugfs("cat /etc/init.d/rcS"), "BusyBox does not run the init scripts")
        debugfs(f"dump {service} {root}/service")
        repo = Path(__file__).resolve().parents[1]
        require(filecmp.cmp(root / "service", repo / "sdk/radxa-zero3e/S20zenith-terminal", shallow=False),
                "wrong HDMI init script in image")
        debugfs(f"dump {can_service} {root}/can-service")
        overlay = sdk / "buildroot/board/rockchip/zenith-zero3e"
        require(filecmp.cmp(root / "can-service", overlay / can_service.lstrip("/"), shallow=False),
                "wrong CAN init script in image")
        debugfs(f"dump /usr/bin/ZenithTerminal {client}")
        cli = root / "zenith_ctrl_cli"
        debugfs(f"dump /usr/bin/zenith_ctrl_cli {cli}")
        if expected_ctrl_cli is not None:
            require(filecmp.cmp(cli, expected_ctrl_cli, shallow=False),
                    "image does not contain the cross-built controller CLI")
        if expected_client is not None:
            require(filecmp.cmp(client, expected_client, shallow=False),
                    "image does not contain the cross-built client")
        needed = subprocess.check_output(["readelf", "-d", client], text=True)
        require("[librockchip_mpp.so.1]" in needed and "[libdrm.so.2]" in needed,
                "expected the HDMI/MPP client, not a desktop or self-check binary")
        (root / "usr").mkdir()
        debugfs(f"rdump /usr/lib {root}/usr")
        debugfs(f"rdump /lib {root}")
        for binary in (client, cli):
            subprocess.run([sys.executable, repo / "tools/check-rk-elf.py", binary, "--rootfs", root],
                           check=True)
    release = (sdk / 'kernel/include/config/kernel.release').read_text().strip()
    return {'sdk': str(sdk), 'kernel_release': release, 'board_ip': '192.168.77.3/24',
            'hostname': 'zenith-zero3e', 'ssh_auth': 'none (empty root password, Dropbear -B)',
            'hdmi_client': '/usr/bin/ZenithTerminal (AArch64, DRM + MPP)',
            'controller_cli': '/usr/bin/zenith_ctrl_cli (AArch64)', 'fit_bootargs': bootargs,
            'startup': 'S10udev -> S19can0 -> S20zenith-terminal -> S40network',
            'package_check': 'boot, rootfs and recovery extracted from update.img match the partition images',
            'images_bytes': sizes, 'image_inspection': 'PASS', 'board_boot': 'not tested'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk-root', type=Path, required=True)
    parser.add_argument('--expected-client', type=Path, help='compare the packaged binary to this build')
    parser.add_argument('--expected-ctrl-cli', type=Path, help='compare the packaged controller CLI to this build')
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    report = check(args.sdk_root.resolve(), args.expected_client, args.expected_ctrl_cli)
    result = json.dumps(report, indent=2) + '\n'
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(result)
    print(result, end='')


if __name__ == '__main__':
    main()
