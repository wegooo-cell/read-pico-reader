#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 mindreset
# SPDX-License-Identifier: Apache-2.0
"""生成正常/损坏 ZIP 并运行解析器。/ Generate valid/malformed ZIPs and exercise the parser."""
import io
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import warnings
import zipfile
from zip_fixture_helpers import with_local_extra

ROOT = Path(__file__).resolve().parents[1]


def main():
    with tempfile.TemporaryDirectory(prefix="zip-reader-") as temp:
        work = Path(temp)
        exe = work / "test"
        subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-g",
                        "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                        "-I" + str(ROOT / "tools/zip_host_stubs"), "-I" + str(ROOT / "main/book"),
                        str(ROOT / "tools/zip_reader_host_test.c"), str(ROOT / "main/book/zip_reader.c"),
                        "-lz", "-o", str(exe)], check=True)
        cases = 0

        def run(mode, data, name="entry.txt", expected=None):
            nonlocal cases
            path = work / "test.zip"
            path.write_bytes(data)
            command = [str(exe), mode, str(path), name]
            if expected is not None:
                payload = work / "expected"
                payload.write_bytes(expected)
                command.append(str(payload))
            subprocess.run(command, check=True)
            cases += 1

        def archive(content, method=zipfile.ZIP_DEFLATED, comment=b"", stream=False):
            class Streaming(io.BytesIO):
                def seekable(self): return False
                def seek(self, *args): raise OSError("stream")
            buffer = Streaming() if stream else io.BytesIO()
            with zipfile.ZipFile(buffer, "w", compression=method) as z:
                z.writestr("entry.txt", content)
                z.comment = comment
            return buffer.getvalue()

        payload = ("中文文本\n" * 1000).encode()
        for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            for data in (b"", b"hello", payload, bytes(range(256)) * 100, os.urandom(128 * 1024)):
                run("read", archive(data, method), expected=data)
                run("prefix", archive(data, method), expected=data)
        run("read", archive(payload, stream=True), expected=payload)
        run("read", archive(payload, comment=b"x" * 65535), expected=payload)
        run("read", archive(b"x" * (8 * 1024 * 1024)), expected=b"x" * (8 * 1024 * 1024))
        run("reject-extract", archive(b"x" * (8 * 1024 * 1024 + 1)))
        run("prefix", archive(b"x" * (8 * 1024 * 1024 + 1)), expected=b"x" * 257)
        good = archive(payload)
        footer = b"[*AT*]07E0923EF25849B8A8359DF04603887C"
        run("read", good + footer, expected=payload)
        run("read", good + b"\n" + footer.lower().replace(b"[*at*]", b"[*AT*]") + b"\r\n", expected=payload)
        run("reject-open", good + b"X" * 80)
        cd = good.index(b"PK\x01\x02")
        eocd = good.rindex(b"PK\x05\x06")

        # 用户书籍的局部头预留；中央目录、32位尺寸、解压边界及CRC继续严格校验。
        # User-book local placeholder; central directory, 32-bit sizes, inflate bounds and CRC stay strict.
        padding = struct.pack('<HHQQ', 1, 16, 0, 0)
        for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            padded = with_local_extra(archive(payload, method), padding)
            run('read', padded, expected=payload)
            run('prefix', padded, expected=payload)
            for malformed in (padding + padding, struct.pack('<HHQ', 1, 8, 0),
                              padding[:-1], struct.pack('<HHQQ', 1, 16, 1, 0),
                              struct.pack('<HHQQ', 1, 16, 0, 1)):
                run('reject-extract', with_local_extra(archive(payload, method), malformed))
            for field, value in ((18, 0xffffffff), (22, 0xffffffff), (14, 0)):
                corrupt = bytearray(padded)
                struct.pack_into('<I', corrupt, field, value)
                run('reject-extract', corrupt)
            corrupt = bytearray(padded)
            central = corrupt.index(b'PK\x01\x02')
            struct.pack_into('<I', corrupt, 14, 42)
            struct.pack_into('<I', corrupt, central + 16, 42)
            run('reject-extract', corrupt)
        run('reject-extract', with_local_extra(archive(payload, stream=True), padding))

        # Some EPUB producers set general-purpose bit 4 even on valid DEFLATE and stored entries.
        # 有些 EPUB 同时为合法的压缩和直存条目标记 bit 4，仍需逐条解压并核对 CRC。
        for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            flagged = bytearray(archive(payload, method))
            central = flagged.index(b"PK\x01\x02")
            for offset in (6, central + 8):
                flags = struct.unpack_from("<H", flagged, offset)[0]
                struct.pack_into("<H", flagged, offset, flags | 0x10)
            run("read", flagged, expected=payload)

        def changed(offset, fmt, value):
            data = bytearray(good)
            struct.pack_into(fmt, data, offset, value)
            return data

        for offset, fmt, value in ((cd + 8, "<H", 1), (cd + 10, "<H", 99),
                                   (cd + 20, "<I", 0xffffffff), (cd + 24, "<I", 0xffffffff),
                                   (cd + 42, "<I", cd), (cd + 34, "<H", 1),
                                   (eocd + 4, "<H", 1), (eocd + 10, "<H", 513),
                                   (eocd + 16, "<I", 0xffffffff), (cd + 28, "<H", 1025)):
            run("reject-open", changed(offset, fmt, value))
        for offset, fmt, value in ((0, "<I", 0), (8, "<H", 0), (26, "<H", 500),
                                   (28, "<H", 65535), (14, "<I", 0), (30, "<B", 33)):
            run("reject-extract", changed(offset, fmt, value))
        damaged = bytearray(good)
        damaged[40] ^= 0xff
        run("reject-extract", damaged)
        wrong_crc = changed(cd + 16, "<I", 42)
        struct.pack_into("<I", wrong_crc, 14, 42)
        run("reject-extract", wrong_crc)
        too_small = changed(cd + 24, "<I", 1)
        struct.pack_into("<I", too_small, 22, 1)
        run("reject-extract", too_small)
        run("reject-extract", changed(18, "<I", 0xffffffff))
        run("reject-open", good[:-1])
        run("reject-open", b"not a ZIP")
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w"): pass
        run("empty", buffer.getvalue())
        for count in (8193, 32767, 32768):
            buffer = io.BytesIO()
            with zipfile.ZipFile(buffer, "w") as z:
                for i in range(count): z.writestr(f"e{i}", b"")
            run("empty" if count <= 32767 else "reject-open", buffer.getvalue())

        # 有界单盘 ZIP64（EOCD + Locator + 中央目录/本地头 0x0001 扩展）应通过；越界/不一致必须拒绝。
        # Bounded single-disk ZIP64 (EOCD + Locator + CD/local 0x0001) passes; oversized/mismatched rejects.
        def with_zip64_eocd(raw, force_sentinels=True, z64_disks=1, z64_count_override=None):
            eocd_off = raw.rindex(b"PK\x05\x06")
            disk, cd_disk, n_disk, n_tot, cd_size, cd_off, com_len = struct.unpack_from("<HHHHIIH", raw, eocd_off + 4)
            z64_off = eocd_off
            use_cnt = n_tot if z64_count_override is None else z64_count_override
            z64_eocd = struct.pack("<IQHHIIQQQQ", 0x06064b50, 44, 45, 45, 0, 0, use_cnt, use_cnt, cd_size, cd_off)
            z64_loc = struct.pack("<IIQI", 0x07064b50, 0, z64_off, z64_disks)
            new_eocd = struct.pack("<IHHHHIIH", 0x06054b50,
                                   0xffff if force_sentinels else disk,
                                   0xffff if force_sentinels else cd_disk,
                                   0xffff if force_sentinels else n_disk,
                                   0xffff if force_sentinels else n_tot,
                                   0xffffffff if force_sentinels else cd_size,
                                   0xffffffff if force_sentinels else cd_off,
                                   com_len) + raw[eocd_off + 22:]
            return raw[:eocd_off] + z64_eocd + z64_loc + new_eocd

        def with_zip64_entry_extra(raw, cd_unp_sentinel=True, cd_pkd_sentinel=True, cd_off_sentinel=False,
                                   local_sentinel=True, unp_override=None, pkd_override=None):
            data = bytearray(raw)
            cd_off = data.index(b"PK\x01\x02")
            eocd_off = data.rindex(b"PK\x05\x06")
            pkd = struct.unpack_from("<I", data, cd_off + 20)[0]
            unp = struct.unpack_from("<I", data, cd_off + 24)[0]
            loc_off = struct.unpack_from("<I", data, cd_off + 42)[0]
            u_val = unp if unp_override is None else unp_override
            p_val = pkd if pkd_override is None else pkd_override
            if local_sentinel:
                loc_extra = struct.pack("<HHQQ", 1, 16, u_val, p_val)
                data = bytearray(with_local_extra(bytes(data), loc_extra))
                struct.pack_into("<II", data, 18, 0xffffffff, 0xffffffff)
                cd_off = data.index(b"PK\x01\x02")
                eocd_off = data.rindex(b"PK\x05\x06")
            cd_extra_body = b""
            if cd_unp_sentinel:
                struct.pack_into("<I", data, cd_off + 24, 0xffffffff)
                cd_extra_body += struct.pack("<Q", u_val)
            if cd_pkd_sentinel:
                struct.pack_into("<I", data, cd_off + 20, 0xffffffff)
                cd_extra_body += struct.pack("<Q", p_val)
            if cd_off_sentinel:
                struct.pack_into("<I", data, cd_off + 42, 0xffffffff)
                cd_extra_body += struct.pack("<Q", loc_off)
            if not cd_extra_body:
                cd_extra_body = struct.pack("<QQ", u_val, p_val)
            cd_extra = struct.pack("<HH", 1, len(cd_extra_body)) + cd_extra_body
            name_len, old_extra_len = struct.unpack_from("<HH", data, cd_off + 28)
            insert_at = cd_off + 46 + name_len + old_extra_len
            struct.pack_into("<H", data, cd_off + 30, old_extra_len + len(cd_extra))
            data[insert_at:insert_at] = cd_extra
            eocd_off += len(cd_extra)
            old_cd_size = struct.unpack_from("<I", data, eocd_off + 12)[0]
            struct.pack_into("<I", data, eocd_off + 12, old_cd_size + len(cd_extra))
            return bytes(data)

        for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            base_z = archive(payload, method)
            run("read", with_zip64_eocd(base_z, force_sentinels=True), expected=payload)
            run("read", with_zip64_eocd(base_z, force_sentinels=False), expected=payload)
            run("read", with_zip64_eocd(with_zip64_entry_extra(base_z, cd_off_sentinel=True)), expected=payload)
            run("read", with_zip64_entry_extra(base_z, cd_unp_sentinel=False, cd_pkd_sentinel=False, local_sentinel=False), expected=payload)
        run("reject-open", with_zip64_eocd(good, z64_disks=2))
        run("reject-open", with_zip64_eocd(good, z64_count_override=32768))
        run("reject-open", with_zip64_entry_extra(good, unp_override=300 * 1024 * 1024, local_sentinel=False))
        # Mismatched ZIP64 CD extra without sentinel must still be rejected.
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as z:
            info = zipfile.ZipInfo("entry.txt")
            info.extra = struct.pack("<HHQQ", 1, 16, 1, 0)
            z.writestr(info, b"")
        run("reject-open", buffer.getvalue())
        # Duplicate 0-byte directory entries are tolerated; duplicate regular files are rejected.
        buffer = io.BytesIO()
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", UserWarning)
            with zipfile.ZipFile(buffer, "w") as z:
                z.writestr("Images/", b"")
                z.writestr("Images/", b"")
                z.writestr("entry.txt", payload)
        run("read", buffer.getvalue(), expected=payload)
        buffer = io.BytesIO()
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", UserWarning)
            with zipfile.ZipFile(buffer, "w") as z:
                z.writestr("entry.txt", b"one")
                z.writestr("entry.txt", b"two")
        run("reject-open", buffer.getvalue())
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w", compression=zipfile.ZIP_DEFLATED) as z:
            z.writestr("正文/第一章.xhtml", payload)
        run("read", buffer.getvalue(), name="正文/第一章.xhtml", expected=payload)
        print(f"ZIP parser: {cases} normal, limit and malformed cases passed (host zlib inflate adapter)")


if __name__ == "__main__":
    main()
