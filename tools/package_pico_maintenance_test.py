#!/usr/bin/env python3
"""Bundle local PICO maintenance bootstrap and website-format OTA assets."""
import argparse
import json
from pathlib import Path
import re
from zipfile import ZIP_DEFLATED, ZipFile

from package_pico import EXPECTED, digest, image_info, partition_entries

LAYOUT = "pico-single-main-v1"
BOARD = "RDP-G01-W"
SITE = "https://wegooo-cell.github.io/read-pico-reader"


def version(build):
    return json.loads((build / "single-main-verification.json").read_text())["version"]


def rc_number(value):
    match = re.fullmatch(r"0\.3\.3-rc([0-9]+)", value)
    if not match:
        raise ValueError(f"Expected a local 0.3.3 release candidate, got {value}")
    return int(match[1])


def entry(build, name):
    return (build / name).read_bytes()


def package(rescue_dir, bootstrap_dir, ota_dir, output):
    table_name = "partition_table/partition-table.bin"
    partitions = entry(rescue_dir, table_name)
    if partition_entries(partitions) != EXPECTED or any(
        entry(build, table_name) != partitions for build in (bootstrap_dir, ota_dir)
    ):
        raise ValueError("Builds must match the same single-main PICO layout")
    for directory in (rescue_dir, bootstrap_dir, ota_dir):
        config = (directory / "config/sdkconfig.h").read_text()
        if "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE" in config:
            raise ValueError("The maintenance layout must not enable dual-slot automatic rollback")
    bootstrap_version, ota_version = version(bootstrap_dir), version(ota_dir)
    if rc_number(ota_version) <= rc_number(bootstrap_version):
        raise ValueError("The OTA candidate needs a later version than the bootstrap")
    app = "Read_Pico.bin"
    rescue_path = rescue_dir / "KiikoRead_Rescue.bin"
    rescue = rescue_path.read_bytes()
    rescue_version = rescue[48:80].split(b"\0", 1)[0].decode()
    rescue_info = image_info(rescue_path, "KiikoRead_Rescue", EXPECTED["rescue"][3], rescue_version)
    bootstrap_info = image_info(bootstrap_dir / app, "Read_Pico", EXPECTED["reader"][3], bootstrap_version)
    ota_info = image_info(ota_dir / app, "Read_Pico", EXPECTED["reader"][3], ota_version)
    bootstrap_image, ota_image = entry(bootstrap_dir, app), entry(ota_dir, app)
    if rescue not in bootstrap_image or rescue in ota_image:
        raise ValueError("Only the bootstrap may include the factory maintenance image")

    ota_name = f"Pico-update-{ota_version}.bin"
    manifest = {
        "schema": 1,
        "version": ota_version,
        "project": ota_info["project"],
        "board": BOARD,
        "layout": LAYOUT,
        "minimum_base_version": bootstrap_version,
        "url": f"{SITE}/{ota_name}",
        "size": ota_info["size"],
        "sha256": ota_info["sha256"],
        "notes": "PICO 中文维护模式本地无线升级测试",
    }
    checks = {
        "maintenance": rescue_info,
        "bootstrap": bootstrap_info,
        "ota": ota_info,
        "partition_table_sha256": digest(partitions),
        "device_flashed": False,
        "published": False,
    }
    instructions = f"""# KiikoRead PICO 中文维护模式本地测试

适用于已经迁移到「单主程序 + 独立维护分区」的 PICO。

## 安装中文维护模式

1. 将 `01-TF/TF` 里的 `Pico-update.bin` 和 `Pico-update.bin.sha256` 一起复制到 TF 卡根目录。
2. 在机器上打开「设置 → 维护 → 系统升级 → 进入维护模式」。旧的英文维护页点 **INSTALL FROM TF**，安装 {bootstrap_version}。
3. 回到系统升级页，点「更新维护程序」，再点一次确认。看到「维护程序已更新」后点「进入维护模式」，即可查看中文界面。

## 在维护模式里验证联网 OTA

1. 让电脑和 PICO 加入同一个局域网，再在电脑上运行 `python3 02-OTA/serve_ota.py`。程序会在 `02-OTA` 生成 `Pico-ota-test.txt`。
2. 将这个文件复制到 TF 卡根目录。PICO 进入中文维护模式后点「联网 OTA」，看到「发现本地 OTA」及目标版本后点「确认 OTA 安装」。
3. 下载、校验和写入都在 PICO 上完成。重启后「系统升级」应显示 {ota_version}。去掉 TF 卡根目录的 `Pico-ota-test.txt` 后，维护模式会回到官网 HTTPS 检查路径。

包内的 `update.json` 使用官网格式。此测试版由电脑在局域网提供，官网没有上架。PICO 仍有独立的「热点上传」入口，供没有保存 Wi-Fi 的设备用浏览器安装。
"""
    files = {
        "使用说明.md": instructions.encode(),
        "01-TF/TF/Pico-update.bin": bootstrap_image,
        "01-TF/TF/Pico-update.bin.sha256": f"{bootstrap_info['sha256']}  Pico-update.bin\n".encode(),
        f"02-OTA/{ota_name}": ota_image,
        f"02-OTA/{ota_name}.sha256": f"{ota_info['sha256']}  {ota_name}\n".encode(),
        "02-OTA/update.json": (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode(),
        "02-OTA/serve_ota.py": Path(__file__).with_name("serve_pico_maintenance_ota.py").read_bytes(),
        "verification.json": (json.dumps(checks, ensure_ascii=False, indent=2) + "\n").encode(),
    }
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(output, "w", ZIP_DEFLATED) as archive:
        for path, content in files.items():
            archive.writestr(path, content)
    with ZipFile(output) as archive:
        assert archive.testzip() is None
        assert all(archive.read(path) == content for path, content in files.items())
    print(json.dumps(checks, ensure_ascii=False))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rescue", required=True, type=Path)
    parser.add_argument("--bootstrap", required=True, type=Path)
    parser.add_argument("--ota", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    package(args.rescue, args.bootstrap, args.ota, args.out)
