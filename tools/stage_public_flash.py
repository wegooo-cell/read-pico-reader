#!/usr/bin/env python3
"""Stage only the files intended for the public HTTPS flashing site."""

from __future__ import annotations

import hashlib
from html.parser import HTMLParser
from pathlib import Path
import shutil
import json
import re
import sys
from urllib.parse import urlparse

from verify_flash_bundle import check, check_archived_releases
from release_assets import hydrate
from metalio_release_assets import stage_metalio


ROOT = Path(__file__).resolve().parents[1]
FLASH = ROOT / "flash"


class LocalLinks(HTMLParser):
    def __init__(self) -> None:
        super().__init__()
        self.links: list[str] = []

    def handle_starttag(self, _tag: str, attrs: list[tuple[str, str | None]]) -> None:
        for key, value in attrs:
            if key in {"href", "src", "manifest"} and value:
                self.links.append(value)


def stage_pico_lumi_ota(flash: Path, output: Path) -> None:
    active_manifest = flash / "pico-lumi-update.json"
    if not active_manifest.is_file():
        return

    # Keep the active single-slot feed and the last alpha feed independently verifiable.
    manifests = [active_manifest]
    alpha_archive = flash / "pico-lumi-alpha-update.json"
    if alpha_archive.is_file():
        manifests.append(alpha_archive)
    version_pattern = r"(\d+)\.(\d+)\.(\d+)-(alpha|beta)\.([1-9]\d*)"
    files = {}
    for binary in flash.glob("Pico-Lumi-update-*.bin"):
        version_from_name = binary.name.removeprefix("Pico-Lumi-update-").removesuffix(".bin")
        assert re.fullmatch(version_pattern, version_from_name), f"invalid Pico Lumi image name: {binary.name}"
        image = binary.read_bytes()
        assert 288 <= len(image) <= 0x760000 and image[0] == 0xE9 and image[12:14] == b"\x09\x00"
        assert image[32:36] == b"\x32\x54\xcd\xab"
        assert image[48:80].split(b"\0")[0].decode("ascii") == version_from_name
        assert image[80:112].split(b"\0")[0] == b"Read_Pico_Lumi"
        assert hashlib.sha256(image[:-32]).digest() == image[-32:]
        files[version_from_name] = (len(image), hashlib.sha256(image).hexdigest())

    def version_key(match: re.Match) -> tuple[int, ...]:
        return tuple(int(match[index]) for index in (1, 2, 3, 5))

    for manifest in manifests:
        feed = json.loads(manifest.read_text(encoding="utf-8"))
        version = feed["version"]
        current = re.fullmatch(version_pattern, version)
        minimum = re.fullmatch(version_pattern, feed["minimum_base_version"])
        assert current and minimum and current[4] == minimum[4] and version_key(minimum) < version_key(current)
        assert manifest != alpha_archive or current[4] == "alpha"
        assert feed["schema"] == 1 and feed["board"] == "RDP-G01-W"
        assert feed["project"] == "Read_Pico_Lumi" and feed["layout"] == "pico-lumi-rescue-v1"
        assert isinstance(feed["notes"], str) and 0 < len(feed["notes"].encode("utf-8")) < 384
        assert feed["url"] == f"https://wegooo-cell.github.io/read-pico-reader/Pico-Lumi-update-{version}.bin"
        assert files.get(version) == (feed["size"], feed["sha256"]), "missing or mismatched Pico Lumi OTA image"

    for binary in flash.glob("Pico-Lumi-update-*.bin"):
        shutil.copy2(binary, output / binary.name)
    for manifest in manifests:
        shutil.copy2(manifest, output / manifest.name)


def stage_metalio_s31_ota(flash: Path, output: Path) -> None:
    active_manifest = flash / "metalio-s31-050-update.json"
    if not active_manifest.is_file():
        return

    version_pattern = r"(\d+)\.(\d+)\.(\d+)-(alpha|beta)\.([1-9]\d*)"
    files = {}
    binaries = [
        *flash.glob("Metalio-S31-update-*-alpha.*.bin"),
        *flash.glob("Metalio-S31-update-*-beta.*.bin"),
    ]
    for binary in binaries:
        version_from_name = binary.name.removeprefix("Metalio-S31-update-").removesuffix(".bin")
        assert re.fullmatch(version_pattern, version_from_name), f"invalid Metalio S31 0.5.0 image name: {binary.name}"
        image = binary.read_bytes()
        assert 288 <= len(image) <= 0x760000 and image[0] == 0xE9 and image[12:14] == b"\x20\x00"
        assert image[32:36] == b"\x32\x54\xcd\xab"
        assert image[48:80].split(b"\0")[0].decode("ascii") == version_from_name
        assert image[80:112].split(b"\0")[0] == b"Kiikoread_Metalio_S31"
        assert hashlib.sha256(image[:-32]).digest() == image[-32:]
        files[version_from_name] = (len(image), hashlib.sha256(image).hexdigest())

    def version_key(match: re.Match) -> tuple[int, ...]:
        return tuple(int(match[index]) for index in (1, 2, 3, 5))

    feed = json.loads(active_manifest.read_text(encoding="utf-8"))
    version = feed["version"]
    current = re.fullmatch(version_pattern, version)
    minimum = re.fullmatch(version_pattern, feed["minimum_base_version"])
    assert current and minimum and current[4] == minimum[4] and version_key(minimum) < version_key(current)
    assert feed["schema"] == 1 and feed["board"] == "Metalio-EINK4-Plus-S31"
    assert feed["project"] == "Kiikoread_Metalio_S31" and feed["layout"] == "metalio-s31-single-main-v1"
    assert isinstance(feed["notes"], str) and 0 < len(feed["notes"].encode("utf-8")) < 384
    assert feed["url"] == f"https://wegooo-cell.github.io/read-pico-reader/Metalio-S31-update-{version}.bin"
    assert files.get(version) == (feed["size"], feed["sha256"]), "missing or mismatched Metalio S31 OTA image"

    for binary in binaries:
        shutil.copy2(binary, output / binary.name)
    shutil.copy2(active_manifest, output / active_manifest.name)


def stage(output: Path, ota_origin: str | None = None) -> None:
    output.mkdir(parents=True, exist_ok=True)
    for name in ("index.html", "notices.html", "manual.html", "site.css", "site.js", "installer-bridge.js", "flasher-integrity.js", "pico-installer.js", "pico-flash-core.js", "metalio-installer.js", "metalio-flash-core.js", "metalio-connection.js", "metalio-flash-reader.js", "metalio-transport.js", "metalio-native-stub.js", "_headers",
                 "manifest.json", "toc-preview.png", "firmware.bin",
                 "bootloader.bin", "partitions.bin", "ota_data_initial.bin", "Pico-update.bin", "update.json"):
        if (FLASH / name).is_file(): shutil.copy2(FLASH / name, output / name)
    # 官网仅发布展示资源与用户说明；内部构建及调试记录不进入网站。
    # Publish website assets and the user manual, excluding private build and debug files.
    shutil.copytree(FLASH / "assets", output / "assets", dirs_exist_ok=True)
    # 中文：只复制仓库中的公开说明书（正文、检索索引、图解、PDF）。
    # English: Copy the curated public manual, never its local rendering/debug workspace.
    shutil.copytree(FLASH / "manual", output / "manual", dirs_exist_ok=True)
    if (FLASH / "new-features").is_dir():
        shutil.copytree(FLASH / "new-features", output / "new-features", dirs_exist_ok=True)
    # 中文：只发布构建好的模拟器；宿主源码、个人书库和工具链留在站点外。
    # English: Publish built simulator assets only, excluding sources, personal files and toolchains.
    if (FLASH / "simulator").is_dir():
        shutil.copytree(FLASH / "simulator", output / "simulator", dirs_exist_ok=True)
    version = json.loads((FLASH / "manifest.json").read_text())["version"]
    versioned = FLASH / f"Pico-update-{version}.bin"
    if versioned.is_file(): shutil.copy2(versioned, output / versioned.name)
    hydrate(FLASH, output)
    stage_metalio(FLASH, output)
    stage_pico_lumi_ota(FLASH, output)
    stage_metalio_s31_ota(FLASH, output)
    # 保留已发布版本的固定下载地址，避免旧清单缓存或正在进行的更新突然遇到 404。
    # Keep immutable published URLs so cached manifests and in-flight updates do not suddenly get a 404.
    for upgrade in FLASH.glob("Pico-update-*.bin"):
        name = re.fullmatch(r"Pico-update-(\d+\.\d+\.\d+(?:-rc\d+)?)\.bin", upgrade.name)
        if not name: continue
        with upgrade.open("rb") as source:
            header = source.read(112)
        assert header[48:80].split(b"\0")[0].decode("ascii") == name[1], "historical upgrade version mismatch"
        assert header[80:112].split(b"\0")[0] == b"Read_Pico", "historical upgrade project mismatch"
        shutil.copy2(upgrade, output / upgrade.name)
    # 按验证后的正式目录发布历史清单与基础包，不递归上传本地测试文件。
    # Publish only verified archived manifests/base parts, excluding local test files.
    # 最新基础包来自 Release；兼容性检查使用已经校验过的站点镜像。
    # The latest base comes from Release; compare archives with the verified staged image.
    archives = check_archived_releases(FLASH, output / "partitions.bin", output)
    previous = json.loads((FLASH / 'manifest.json').read_text()).get('previous_version')
    if previous:
        assert any(item['version'] == previous for item in archives), 'previous official release is missing'
    if (FLASH / "releases.json").is_file():
        shutil.copy2(FLASH / "releases.json", output / "releases.json")
        shutil.copy2(FLASH / "versions.js", output / "versions.js")
        for release in archives:
            destination = output / Path(release["manifest"]).parent
            destination.mkdir(parents=True, exist_ok=True)
            shutil.copy2(FLASH / release["manifest"], destination / "manifest.json")
            for name in ("bootloader.bin", "partitions.bin", "ota_data_initial.bin"):
                shutil.copy2(FLASH / Path(release["manifest"]).parent / name, destination / name)
    shutil.copytree(FLASH / "vendor/web", output / "vendor/web", dirs_exist_ok=True)
    shutil.copy2(FLASH / "vendor/LICENSE", output / "vendor/LICENSE")
    shutil.copytree(FLASH / "vendor/metalio", output / "vendor/metalio", dirs_exist_ok=True)
    licenses = {
        ROOT / "licenses/Apache-2.0.txt": "Apache-2.0.txt",
        ROOT / "licenses/kiikoread-Personal-Study-1.0.txt": "kiikoread-Personal-Study-1.0.txt",
        ROOT / "licenses/LUCIDE-ISC.txt": "LUCIDE-ISC.txt",
        ROOT / "components/jpegdec/LICENSE": "JPEGDEC-APACHE-2.0.txt",
        ROOT / "licenses/LGPL-3.0.txt": "LGPL-3.0.txt",
        ROOT / "licenses/GPL-3.0.txt": "GPL-3.0.txt",
        ROOT / "components/read_pico_search/LICENSE.pypinyin": "PYPINYIN-MIT.txt",
        ROOT / "main/assets/OFL-Noto.txt": "OFL-Noto.txt",
        ROOT / "licenses/CrossMux-MIT.txt": "CROSSMUX-MIT.txt",
        ROOT / "licenses/AnimateIcons-MIT.txt": "AnimateIcons-MIT.txt",
        ROOT / "licenses/FreeInk-SDK-MIT.txt": "FREEINK-SDK-MIT.txt",
        ROOT / "licenses/Metalio-MIT.txt": "METALIO-MIT.txt",
        ROOT / "licenses/WebP-BSD-3-Clause.txt": "WebP-BSD-3-Clause.txt",
        ROOT / "licenses/lowzag-MIT.txt": "lowzag-MIT.txt",
    }
    (output / "licenses").mkdir(exist_ok=True)
    for source, name in licenses.items():
        shutil.copy2(source, output / "licenses" / name)
    shutil.copy2(ROOT / "LICENSE", output / "LICENSE")
    (output / ".nojekyll").touch()

    for page in ("index.html", "notices.html", "manual.html", "manual/index.html", "metalio/index.html"):
        links = LocalLinks()
        links.feed((output / page).read_text(encoding="utf-8"))
        for link in links.links:
            parsed = urlparse(link)
            if parsed.scheme or parsed.netloc or not parsed.path:
                continue
            target = (output / Path(page).parent / parsed.path).resolve()
            if target.is_dir(): target = target / 'index.html'
            assert target.is_relative_to(output.resolve()) and target.is_file(), (
                f"broken local link in {page}: {link}")
    feed = json.loads((output / 'update.json').read_text())
    # 用户指定GitHub Pages为默认OTA源；只接受固件已允许的两个HTTPS来源。
    # The user selected GitHub Pages for OTA; retain the firmware's exact HTTPS allowlist.
    origin = ota_origin or feed['url'].rsplit('/', 1)[0]
    assert origin in ('https://kiikoread.com', 'https://wegooo-cell.github.io/read-pico-reader')
    feed['url'] = origin + '/' + f'Pico-update-{version}.bin'
    (output / 'update.json').write_text(json.dumps(feed, ensure_ascii=False, indent=2) + '\n')
    check(output)
    files = list(output.rglob("*"))
    count = sum(path.is_file() for path in files)
    size = sum(path.stat().st_size for path in files if path.is_file())
    print(f"Public site: {count} files, {size} bytes")


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument('output', nargs='?', type=Path, default=ROOT / '_site')
    parser.add_argument('--ota-origin', choices=['https://kiikoread.com', 'https://wegooo-cell.github.io/read-pico-reader'])
    args = parser.parse_args()
    stage(args.output, args.ota_origin)
