#!/usr/bin/env python3
"""Exercise the production PICO MFPK and GFC4 implementations on a real TrueType face."""
import ctypes as c
import hashlib
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
OK, SIZE, UNSUPPORTED, CRC, NO_SPACE = 0, 0x104, 0x106, 0x109, 0x7d01
FONT_LIMIT = 7 * 1024 * 1024 - 64 * 1024
FontProgress = c.CFUNCTYPE(None, c.c_uint)


def sfnt_tables(data):
    tables = {}
    for index in range(struct.unpack_from(">H", data, 4)[0]):
        tag, _, offset, size = struct.unpack_from(">4sIII", data, 12 + index * 16)
        tables[tag] = data[offset:offset + size]
    return tables


class Glyph(c.Structure):
    _fields_ = [("left", c.c_int16), ("top", c.c_int16), ("advance", c.c_int16),
                ("width", c.c_uint16), ("height", c.c_uint16)]


def signatures(lib):
    p, u, q, h = c.c_void_p, c.c_uint32, c.c_uint64, c.c_uint16
    lib.pico_mfpk_install.argtypes = (c.c_char_p, c.c_char_p, c.c_size_t)
    lib.pico_mfpk_install_with_progress.argtypes = (*lib.pico_mfpk_install.argtypes, FontProgress)
    lib.pico_mfpk_matches_source.argtypes = (c.c_char_p, c.c_char_p)
    lib.pico_mfpk_matches_source.restype = c.c_bool
    lib.pico_mfpk_open.argtypes = (c.c_int, c.c_bool, c.POINTER(p))
    lib.pico_mfpk_close.argtypes = (p,)
    lib.pico_mfpk_release_blocks.argtypes = (p,)
    lib.pico_mfpk_length.argtypes, lib.pico_mfpk_length.restype = (p,), u
    lib.pico_mfpk_sha.argtypes, lib.pico_mfpk_sha.restype = (p,), p
    lib.pico_mfpk_read.argtypes, lib.pico_mfpk_read.restype = (p, u, p, c.c_size_t), c.c_bool
    key = (c.c_bool, q, u, u, u, h, h)
    lib.pico_gfc_get.argtypes, lib.pico_gfc_get.restype = key + (c.POINTER(Glyph), c.POINTER(p)), c.c_bool
    lib.pico_gfc_put.argtypes, lib.pico_gfc_put.restype = key + (c.POINTER(Glyph), p), None
    lib.pico_gfc_flush.argtypes, lib.pico_gfc_flush.restype = (u, u), None
    lib.pico_gfc_release.restype = None


def read_pack(lib, fd, verify):
    pack = c.c_void_p()
    assert lib.pico_mfpk_open(fd, verify, c.byref(pack)) == OK
    return pack


def exercise_mfpk(lib, source, work):
    packed, copied = work / "face.mfpk", work / "copy.mfpk"
    capacity = FONT_LIMIT
    convert = lambda src, dst, limit=FONT_LIMIT: lib.pico_mfpk_install(
        os.fsencode(src), os.fsencode(dst), limit)
    assert convert(source, packed, 1024) == NO_SPACE and not packed.exists()
    milestones = []
    progress = FontProgress(milestones.append)

    def install_reported(src, dst, capacity=FONT_LIMIT):
        milestones.clear()
        return lib.pico_mfpk_install_with_progress(os.fsencode(src), os.fsencode(dst), capacity, progress)

    status = install_reported(source, packed, capacity)
    if status == NO_SPACE:
        assert not packed.exists()
        capacity = 12 * 1024 * 1024
        status = install_reported(source, packed, capacity)
    assert status == OK
    assert milestones == sorted(milestones) and milestones[-1] == 88
    assert all(stage in milestones for stage in (12, 72, 80))
    assert len({value // 4 for value in milestones if 12 <= value <= 72}) >= 12
    assert convert(source, packed) != OK  # Exclusive staging cannot replace a file in use.
    data = packed.read_bytes()
    assert install_reported(packed, copied, capacity) == OK and copied.read_bytes() == data
    assert lib.pico_mfpk_matches_source(os.fsencode(packed), os.fsencode(source))
    assert lib.pico_mfpk_matches_source(os.fsencode(packed), os.fsencode(copied))
    changed = work / "same-name.ttf"
    changed.write_bytes(source.read_bytes() + b"\x00")
    assert not lib.pico_mfpk_matches_source(os.fsencode(packed), os.fsencode(changed))
    assert convert(packed, work / "too-small.mfpk", len(data) - 1) == NO_SPACE
    assert not (work / "too-small.mfpk").exists()
    assert milestones == sorted(milestones) and milestones[-1] == 88 and 80 in milestones
    original = source.read_bytes()
    with packed.open("rb") as file:
        face = read_pack(lib, file.fileno(), True)
        assert c.string_at(lib.pico_mfpk_sha(face), 32) == hashlib.sha256(original).digest()
        logical_size = lib.pico_mfpk_length(face)
        font = c.create_string_buffer(logical_size)
        assert lib.pico_mfpk_read(face, 0, font, logical_size)
        src, dst = sfnt_tables(original), sfnt_tables(font.raw)
        for tag in (b"cmap", b"head", b"hhea", b"hmtx", b"loca", b"maxp", b"glyf", b"fvar", b"gvar"):
            if tag in src:
                assert src[tag] == dst[tag], tag
        rng = random.Random(47)
        probe = c.create_string_buffer(257)
        for index in range(80):
            if index % 7 == 0:
                lib.pico_mfpk_release_blocks(face)
            start = rng.randrange(0, logical_size - len(probe))
            assert lib.pico_mfpk_read(face, start, probe, len(probe))
            assert probe.raw == font[start:start + len(probe)]
        assert not lib.pico_mfpk_read(face, logical_size - 128, probe, len(probe))
        lib.pico_mfpk_close(face)

    bad = work / "bad.mfpk"
    for offset, expected in [(16, CRC), (72, UNSUPPORTED), (80, CRC), (len(data) - 1, CRC)]:
        damaged = bytearray(data)
        damaged[offset] ^= 0x80
        bad.write_bytes(damaged)
        rejected = work / "rejected.mfpk"
        assert install_reported(bad, rejected, capacity) == expected and not rejected.exists()
        assert 88 not in milestones
    # On startup the reader loads only the directory; the damaged last block must still fail at read time.
    with bad.open("rb") as file:
        face = read_pack(lib, file.fileno(), False)
        probe = c.create_string_buffer(16)
        assert lib.pico_mfpk_read(face, 0, probe, len(probe))
        assert not lib.pico_mfpk_read(face, logical_size - len(probe), probe, len(probe))
        lib.pico_mfpk_close(face)
    bad.write_bytes(data[:-5])
    assert convert(bad, work / "truncated.mfpk", 1024) == SIZE
    print(f"MFPK {len(original):,} → {len(data):,} bytes. Verified staged progress, exact glyphs and metrics.")


def exercise_gfc(lib, directory):
    glyph = Glyph(-2, 11, 8, 3, 2)
    bitmap = b"\x00\x19\x31\x65\xb8\xff"
    face, media, mount, char, px, style = 123, 9, 4, 0x4e66, 24, 12
    cache_path = directory / "kr-00000007.gfc"
    free = c.CDLL(None).free
    free.argtypes = (c.c_void_p,)

    def get(**changes):
        args = dict(reader=True, font=face, media=media, mount=mount, char=char, px=px, style=style)
        args.update(changes)
        out, output_bitmap = Glyph(), c.c_void_p()
        if not lib.pico_gfc_get(*args.values(), c.byref(out), c.byref(output_bitmap)):
            return None
        bits = c.string_at(output_bitmap, out.width * out.height) if output_bitmap else b""
        free(output_bitmap)
        return bytes(out), bits

    assert get() is None
    lib.pico_gfc_put(True, face, media, mount, char, px, style, c.byref(glyph), bitmap)
    lib.pico_gfc_flush(media, mount + 1)
    assert not cache_path.exists()
    for _ in range(2):
        lib.pico_gfc_put(True, face, media, mount, char, px, style, c.byref(glyph), bitmap)
    lib.pico_gfc_flush(media, mount)
    data = cache_path.read_bytes()
    assert data[:4] == b"GFC4" and len(data) == 24 + 28
    lib.pico_gfc_release()
    assert get() == (bytes(glyph), bitmap)
    assert get(font=face + 4) is None  # Same disk bucket, different face.
    assert get() == (bytes(glyph), bitmap)
    assert get(reader=False) is None and get(px=25) is None and get(style=13) is None
    lib.pico_gfc_release()
    cache_path.write_bytes(data + b"\xff" * 23)
    assert get() == (bytes(glyph), bitmap)  # Keep the valid prefix after an interrupted append.
    lib.pico_gfc_put(True, face, media, mount, char + 1, px, style, c.byref(glyph), bitmap)
    lib.pico_gfc_flush(media, mount)
    lib.pico_gfc_release()
    assert get(char=char + 1, mount=mount + 1) == (bytes(glyph), bitmap)
    lib.pico_gfc_release()
    cache_path.write_bytes(data[:24 + 20])
    assert get() is None
    lib.pico_gfc_release()
    print("GFC4 persistent raster matches byte for byte. Face/style, cache limits and interrupted appends checked.")


if __name__ == "__main__":
    source = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "main/assets/builtin.ttf"
    with tempfile.TemporaryDirectory(prefix="kr-font-") as directory:
        work = Path(directory)
        cache = work / "cache"
        library = work / "pico-font.so"
        vendor = ROOT / "tools/simulator/web/vendor"
        subprocess.run([
            "cc", "-std=gnu11", "-O2", "-fPIC", "-shared", "-Wall", "-Wextra", "-Werror",
            f'-DPICO_GFC_ROOT="{cache}"', "-DESP_ERR_NOT_SUPPORTED=0x106", "-DESP_ERR_INVALID_CRC=0x109",
            "-I" + str(ROOT / "tools/settings_backup_stubs"), "-I" + str(vendor),
            str(ROOT / "main/font/pico_mfpk.c"), str(ROOT / "main/font/pico_gfc.c"),
            str(vendor / "sha256.c"), "-lz", "-o", str(library),
        ], check=True)
        lib = c.CDLL(str(library))
        signatures(lib)
        exercise_mfpk(lib, source, work)
        exercise_gfc(lib, cache)
