#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Validate and package the S31 factory maintenance app and single reader."""
import argparse
import hashlib
import json
import shlex
import struct
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

from build_firmware import check_image, metadata, partition_entries

LAYOUT = "metalio-s31-single-main-v1"
CHIP = 32
GITHUB_PAGES = "https://wegooo-cell.github.io/read-pico-reader/"
TABLE_NAME = "partition_table/partition-table.bin"
BOOTLOADER_NAME = "bootloader/bootloader.bin"
RESCUE_NAME = "KiikoRead_S31_Rescue"
PARTITIONS = {
    "nvs": (1, 2, 0x9000, 0x6000),
    "otadata": (1, 0, 0xF000, 0x2000),
    "phy_init": (1, 1, 0x11000, 0x1000),
    "rescue": (0, 0, 0x20000, 0x180000),
    "reader": (0, 16, 0x1A0000, 0x760000),
    "font": (1, 0x40, 0x900000, 0x6F0000),
    "coredump": (1, 3, 0xFF0000, 0x10000),
}


def verify_app(data, project, version, slot):
    identity = data[48:80].split(b"\0", 1)[0], data[80:112].split(b"\0", 1)[0]
    if (len(data) < 288 or len(data) > slot or data[0] != 0xE9 or
            struct.unpack_from("<H", data, 12)[0] != CHIP or
            struct.unpack_from("<I", data, 32)[0] != 0xABCD5432 or
            identity != (version.encode("ascii"), project.encode("ascii")) or
            data[23] != 1 or hashlib.sha256(data[:-32]).digest() != data[-32:]):
        raise ValueError(f"Invalid S31 image or slot size for {project}")


def write_zip(path, files):
    with ZipFile(path, "w", ZIP_DEFLATED) as package:
        for name, data in files.items():
            package.writestr(name, data)
    with ZipFile(path) as package:
        if package.testzip() or any(package.read(name) != data for name, data in files.items()):
            raise ValueError(f"ZIP readback failed for {path.name}")


def package(reader_dir, rescue_dir, output):
    board = metadata("metalio47")
    version = board["version"]
    reader = (reader_dir / f'{board["project"]}.bin').read_bytes()
    rescue = (rescue_dir / f"{RESCUE_NAME}.bin").read_bytes()
    reader_info = check_image(reader, "metalio47")
    verify_app(reader, board["project"], version, PARTITIONS["reader"][3])
    verify_app(rescue, RESCUE_NAME, version, PARTITIONS["rescue"][3])
    table = (reader_dir / TABLE_NAME).read_bytes()
    for directory in (reader_dir, rescue_dir):
        config = (directory / "config/sdkconfig.h").read_text()
        if "#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1" in config:
            raise ValueError("The single reader cannot use dual-slot rollback")
        if (directory / TABLE_NAME).read_bytes() != table:
            raise ValueError("Reader and maintenance partition tables differ")
    if partition_entries(table) != PARTITIONS:
        raise ValueError("Unexpected S31 partition layout")
    table_end = 32 * len(PARTITIONS)
    if (table[table_end:table_end + 16] != b"\xeb\xeb" + b"\xff" * 14 or
            hashlib.md5(table[:table_end]).digest() != table[table_end + 16:table_end + 32]):
        raise ValueError("Invalid S31 partition table seal")

    plan = json.loads((reader_dir / "flasher_args.json").read_text())
    loader = plan["extra_esptool_args"]
    boot = (reader_dir / BOOTLOADER_NAME).read_bytes()
    if (loader["chip"] != "esp32s31" or int(plan["bootloader"]["offset"], 0) != 0x2000 or
            int(plan["partition-table"]["offset"], 0) != 0x8000 or not 24 <= len(boot) <= 0x6000 or
            boot[0] != 0xE9 or struct.unpack_from("<H", boot, 12)[0] != CHIP):
        raise ValueError("The S31 SDK bootloader does not fit its verified flash range")

    # All-erased otadata selects the factory maintenance app on the first boot.
    # A deliberate Return to reader action selects the already-verified reader image.
    ota = b"\xff" * PARTITIONS["otadata"][3]
    images = {
        "bootloader.bin": (0x2000, boot),
        "partitions.bin": (0x8000, table),
        "ota_data_initial.bin": (PARTITIONS["otadata"][2], ota),
        "rescue.bin": (PARTITIONS["rescue"][2], rescue),
        "reader.bin": (PARTITIONS["reader"][2], reader),
    }
    parts = [{"name": name, "offset": f"0x{address:x}", "size": len(data),
              "sha256": hashlib.sha256(data).hexdigest()} for name, (address, data) in images.items()]
    prefix = ["esptool", "--chip", "esp32s31", "--port", "YOUR_PORT", "--before", loader["before"]]
    flash_args = [value for part in parts for value in (part["offset"], part["name"])]
    erase = shlex.join(prefix + ["--after", "no-reset", "erase-flash"])
    write = shlex.join(prefix + ["--after", "no-reset", "write-flash"] +
                       plan["write_flash_args"] + flash_args)
    # Build the canonical 16 MiB merged image for single-file WebSerial flashing.
    full_bytes = 16 * 1024 * 1024
    merged = bytearray(b"\xff" * full_bytes)
    cursor = 0
    for name, (address, data) in sorted(images.items(), key=lambda item: item[1][0]):
        if cursor > address or address + len(data) > full_bytes:
            raise ValueError(f"Invalid S31 flash overlap/bounds at {name} (0x{address:x})")
        merged[address:address + len(data)] = data
        cursor = address + len(data)
    merged_bytes = bytes(merged)
    merged_name = f"KiikoRead-S31-{version}-full.bin"
    merged_info = {
        "name": merged_name,
        "size": len(merged_bytes),
        "sha256": hashlib.sha256(merged_bytes).hexdigest(),
        "flash_size": full_bytes,
        "app_bytes": len(reader),
    }

    checks = {
        "board": "metalio47", "version": version, "layout": LAYOUT,
        "requires_full_flash_erase_from_legacy": True, "first_boot": "rescue",
        "reader_free_bytes": PARTITIONS["reader"][3] - len(reader),
        "rescue_free_bytes": PARTITIONS["rescue"][3] - len(rescue),
        "bootloader_free_bytes": 0x6000 - len(boot), "parts": parts,
        "merged_full": merged_info,
    }
    min_base = "0.5.0-beta.1" if "-beta." in version else "0.5.0"
    manifest = {
        "schema": 1, "version": version, "project": board["project"],
        "board": "Metalio-EINK4-Plus-S31", "layout": LAYOUT, "minimum_base_version": min_base,
        "url": GITHUB_PAGES + f"Metalio-S31-update-{version}.bin",
        "size": reader_info["size"], "sha256": reader_info["sha256"],
        "notes": f"S31 {version}：目录新增全书搜索与定位预览条（未确认不覆写原进度）；优化目录百分比跳转实时切页；支持250MB漫画EPUB，修复大书背景内存不足及长章重启丢进度；维护模式新增Algorithnm双来源OTA。",
    }
    verification = (json.dumps(checks, ensure_ascii=False, indent=2) + "\n").encode()
    checksum = (reader_info["sha256"] + "  Metalio-S31-update.bin\n").encode()
    output.mkdir(parents=True, exist_ok=True)
    usb_files = {name: data for name, (_, data) in images.items()}
    usb_files["flash-command.txt"] = (erase + "\n" + write + "\n").encode()
    usb_files["verification.json"] = verification
    usb_files["SHA256SUMS.txt"] = "".join(f'{part["sha256"]}  {part["name"]}\n' for part in parts).encode()
    usb_files["使用说明.txt"] = (
        f"S31 {version} 本地全量包，适用 Metalio E-INK4 Plus V1.5。\n"
        "旧版迁移前导出配置与阅读资料，单独备份机内书籍和逐机 VCOM。取出 TF 卡。\n"
        "确认设备和串口，再替换 flash-command.txt 中的 YOUR_PORT。先擦除整颗板载 Flash，再写入五个镜像。\n"
        "重新上电进入维护模式，选择返回阅读器开始使用。原 /flash/books/ 中的书籍放到 TF 卡的 books/Metalio-Internal/，保留原有目录结构，再恢复设置备份。\n"
        "新布局之后的 TF 升级使用应用更新包，进入维护模式安装。\n"
        "本包未刷机验证。\n"
    ).encode()
    write_zip(output / f"kiikoread-s31-{version}-USB.zip", usb_files)
    write_zip(output / f"kiikoread-s31-{version}-TF.zip", {
        "Metalio-S31-update.bin": reader, "Metalio-S31-update.bin.sha256": checksum,
        "使用说明.txt": "仅供已安装 S31 0.5.0 新布局的设备。两个文件放在 TF 卡根目录，在维护模式选择 TF 卡升级。\n".encode(),
    })
    (output / "verification.json").write_bytes(verification)
    (output / "metalio-s31-050-update.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
    (output / f"Metalio-S31-update-{version}.bin").write_bytes(reader)
    (output / merged_name).write_bytes(merged_bytes)
    return checks


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reader", required=True, type=Path)
    parser.add_argument("--rescue", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    print(json.dumps(package(args.reader, args.rescue, args.output), ensure_ascii=False, indent=2))
