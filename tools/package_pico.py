#!/usr/bin/env python3
"""Package the independently built PICO main and maintenance applications. Never open a serial port."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
from zipfile import ZipFile, ZIP_DEFLATED

from build_firmware import partition_entries

EXPECTED = {
    "nvs": (1, 2, 0x9000, 0x6000), "otadata": (1, 0, 0xF000, 0x2000),
    "phy_init": (1, 1, 0x11000, 0x1000), "rescue": (0, 0, 0x20000, 0x180000),
    "reader": (0, 16, 0x1A0000, 0x760000), "font": (1, 64, 0x900000, 0x700000),
}

def digest(data):
    return hashlib.sha256(data).hexdigest()

def image_info(path, project, limit, version):
    data = path.read_bytes()
    if not 288 <= len(data) <= limit or data[0] != 0xE9 or data[23] != 1:
        raise ValueError(f"Invalid size or app header for {project}")
    if struct.unpack_from("<H", data, 12)[0] != 9 or struct.unpack_from("<I", data, 32)[0] != 0xABCD5432:
        raise ValueError(f"Wrong chip or app descriptor for {project}")
    if data[80:112].split(b"\0", 1)[0] != project.encode() or data[48:80].split(b"\0", 1)[0] != version.encode():
        raise ValueError(f"App identity mismatch for {project}")
    if digest(data[:-32]) != data[-32:].hex():
        raise ValueError(f"Invalid embedded ESP image digest for {project}")
    return {"project": project, "version": version, "size": len(data),
            "slot_size": limit, "free_bytes": limit - len(data), "sha256": digest(data)}

def package(main, rescue, out):
    partitions = (main / "partition_table/partition-table.bin").read_bytes()
    if partition_entries(partitions) != EXPECTED or partitions != (rescue / "partition_table/partition-table.bin").read_bytes():
        raise ValueError("Main and maintenance must have the same verified layout")
    for folder in (main, rescue):
        cfg = (folder / "config/sdkconfig.h").read_text()
        if "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE" in cfg:
            raise ValueError("Rollback enabled for single main layout")
        if 'CONFIG_ESPTOOLPY_FLASHSIZE "16MB"' not in cfg:
            raise ValueError("The image must target the 16 MiB PICO")
    version = json.loads((main / "single-main-verification.json").read_text())["version"]
    main_info = image_info(main / "Read_Pico.bin", "Read_Pico", EXPECTED["reader"][3], version)
    rescue_info = image_info(rescue / "KiikoRead_Rescue.bin", "KiikoRead_Rescue", EXPECTED["rescue"][3], version)
    boot = (main / "bootloader/bootloader.bin").read_bytes()
    otadata = (main / "ota_data_initial.bin").read_bytes()
    if len(boot) > 0x8000 or boot[0] != 0xE9 or struct.unpack_from("<H", boot, 12)[0] != 9:
        raise ValueError("Invalid PICO bootloader")
    if otadata != bytes([0xff]) * EXPECTED["otadata"][3]:
        raise ValueError("Initial OTA selection must boot the factory maintenance application")

    out.mkdir(parents=True, exist_ok=True)
    tf = out / "TF"
    tf.mkdir(exist_ok=True)
    app = tf / "Pico-update.bin"
    shutil.copyfile(main / "Read_Pico.bin", app)
    checksum = tf / "Pico-update.bin.sha256"
    checksum.write_text(f"{main_info['sha256']}  {app.name}\n")
    parts = [
        ("bootloader.bin", 0, boot),
        ("partitions.bin", 0x8000, partitions),
        ("maintenance-boot.bin", EXPECTED["otadata"][2], otadata),
        ("rescue.bin", EXPECTED["rescue"][2], (rescue / "KiikoRead_Rescue.bin").read_bytes()),
        (app.name, EXPECTED["reader"][2], app.read_bytes()),
        ("initialize-font.bin", EXPECTED["font"][2], bytes([0xff]) * EXPECTED["font"][3]),
    ]
    assert all(off2 >= off1 + len(data) for (_, off1, data), (_, off2, _) in zip(parts, parts[1:]))
    assert all(off >= 0xF000 or off + len(data) <= 0x9000 for _, off, data in parts)
    assert parts[-1][1] + len(parts[-1][2]) == 16 * 1024 * 1024

    manifest = {"name": "KiikoRead PICO 单主程序迁移测试", "version": version,
                "new_install_prompt_erase": False, "builds": [{"chipFamily": "ESP32-S3", "parts": [
                    {"path": name, "offset": address, "size": len(data), "sha256": digest(data)}
                    for name, address, data in parts]}]}
    command = "python -m esptool --chip esp32s3 --port PORT write-flash --flash-mode dio --flash-size 16MB --flash-freq 80m"
    command += "".join(f" {address:#x} {name}" for name, address, _ in parts)
    report = {"main": main_info, "maintenance": rescue_info, "bootloader_sha256": digest(boot),
              "partitions": EXPECTED, "partition_table_sha256": digest(partitions),
              "automatic_rollback": False, "device_flashed": False,
              "initial_boot": "maintenance", "network_update": "local Wi-Fi access point"}
    (out / "verification.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n")

    notes = """# KiikoRead PICO 单主程序迁移测试

## 初次迁移

1. 旧 KiikoRead 先进入「设置 → 维护 → 保存与恢复」，把配置和阅读记录备份到 TF。保留根目录的配置备份及其伴随文件。先把原来仅在机身的书籍复制到 TF 的 books 目录，保留相对路径和原文件名。字体文件单独备份。配置备份保存字体路径，字体文件需另外移出旧机身。
2. 这个 USB 包只供首次跨分区迁移。它会写入新分区和维护程序，并初始化 7 MiB 字体区。旧机内文件区和固件槽会被覆盖。包内写入范围跳过 NVS，没有全片擦除步骤。它不适用于 S31。
3. 第一次使用 USB 包后会进入维护模式。点 START READER 启动随包安装的主程序。插入原 TF 卡，从设置恢复旧备份。旧机身书籍的进度和书签会转换为 /sdcard/books 下对应文件的路径。

## 同一布局升级

- 维护模式的 INSTALL FROM TF 识别 TF 根目录的 Pico-update.bin 和 Pico-update.bin.sha256 两个文件。
- START WI-FI UPDATE 会打开有临时密码的本机热点。连上热点后访问 192.168.4.1，选择本地固件并输入随包提供的 SHA-256。
- 维护程序只写主程序分区。更新中断后留在维护模式，可重新安装。主程序校验失败时，引导器启动独立维护程序。恢复入口也可在主程序的「设置 → 维护 → 系统升级」打开。
- 主程序无法操作且仍被引导器判作有效时，可以用 USB ROM 工具核对新分区表后，只把 maintenance-boot.bin 写入 0xF000，以选择维护程序。旧双槽分区的 OTA 元数据地址不同。

本包只在本地构建和校验，尚未刷机。后续测试重点是触屏、TF 读写和恢复、更新过程中断电、维护模式热点。
"""
    archive = out / "KiikoRead-PICO-单主程序-迁移测试-USB.zip"
    with ZipFile(archive, "w", ZIP_DEFLATED) as zip_file:
        for name, _, data in parts:
            zip_file.writestr(name, data)
        zip_file.writestr(checksum.name, checksum.read_bytes())
        zip_file.writestr("manifest.json", json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
        zip_file.writestr("flash-command.txt", command + "\n")
        zip_file.writestr("SHA256SUMS.txt", "".join(f"{digest(data)}  {name}\n" for name, _, data in parts))
        zip_file.writestr("使用说明.md", notes)
    (out / "使用说明.md").write_text(notes)
    (out / "SHA256SUMS.txt").write_text(
        f"{digest(archive.read_bytes())}  {archive.name}\n{main_info['sha256']}  TF/{app.name}\n")
    print(json.dumps(report, ensure_ascii=False))

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--main", required=True, type=Path)
    parser.add_argument("--rescue", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    package(args.main, args.rescue, args.output)
