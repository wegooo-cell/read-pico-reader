#!/usr/bin/env python3
# SPDX-License-Identifier: LicenseRef-Kiikoread-Personal-Study-1.0
"""Merge the Simple OS face with PICO's previous outline and bitmap coverage."""

import argparse
from pathlib import Path
import struct
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
PICO_ASSETS = ROOT / "boards/pico/src/main/assets"
PIF4_HEADER = struct.Struct("<4sIII")
PIF4_PX = 24
PIF4_BLOCK = 32
PIF4_RECORD = 5 + PIF4_PX * PIF4_PX // 2


def decode_pif4(blob):
    magic, count, pixels, block = PIF4_HEADER.unpack_from(blob)
    if (magic, pixels, block) != (b"PIF4", PIF4_PX, PIF4_BLOCK):
        raise ValueError("expected PIF4 with 24px glyphs and 32 glyphs per block")
    points = struct.unpack_from(f"<{count}H", blob, PIF4_HEADER.size)
    if list(points) != sorted(set(points)):
        raise ValueError("PIF4 codepoints must be unique and sorted")
    blocks = (count + block - 1) // block
    index = PIF4_HEADER.size + 2 * count
    offsets = struct.unpack_from(f"<{blocks + 1}I", blob, index)
    data = memoryview(blob)[index + 4 * len(offsets):]
    if offsets[0] != 0 or offsets[-1] != len(data):
        raise ValueError("invalid PIF4 offsets")
    records = {}
    for i in range(blocks):
        decoded = zlib.decompress(data[offsets[i]:offsets[i + 1]])
        if len(decoded) != min(block, count - i * block) * PIF4_RECORD:
            raise ValueError("invalid PIF4 block length")
        for j in range(0, len(decoded), PIF4_RECORD):
            records[points[i * block + j // PIF4_RECORD]] = decoded[j:j + PIF4_RECORD]
    return records


def encode_pif4(records):
    points = sorted(records)
    offsets = [0]
    data = bytearray()
    for i in range(0, len(points), PIF4_BLOCK):
        raw = b"".join(records[point] for point in points[i:i + PIF4_BLOCK])
        data.extend(zlib.compress(raw, level=9))
        offsets.append(len(data))
    return (
        PIF4_HEADER.pack(b"PIF4", len(points), PIF4_PX, PIF4_BLOCK)
        + struct.pack(f"<{len(points)}H", *points)
        + struct.pack(f"<{len(offsets)}I", *offsets)
        + data
    )


def metrics(font):
    hhea = font["hhea"]
    return font["head"].unitsPerEm, hhea.ascent, hhea.descent, hhea.lineGap, font["OS/2"].usWeightClass


def merge_fonts(simple_path, previous_path, out):
    from fontTools.merge import Merger
    from fontTools.subset import Options, Subsetter
    from fontTools.ttLib import TTFont

    with (
        tempfile.TemporaryDirectory(prefix="pico-font-sync-") as scratch,
        TTFont(simple_path, recalcTimestamp=False) as simple,
        TTFont(previous_path, recalcTimestamp=False) as previous,
    ):
        if metrics(simple) != metrics(previous):
            raise ValueError("Simple OS and PICO fonts must use matching metrics and weight")
        simple_points = set(simple.getBestCmap())
        previous_points = set(previous.getBestCmap())
        legacy = previous_points - simple_points
        licenses = [name for name in previous["name"].names if name.nameID in (13, 14)]
        options = Options()
        options.layout_features = []
        options.layout_closure = False
        options.notdef_outline = True
        subset = Subsetter(options=options)
        subset.populate(unicodes=legacy)
        subset.subset(previous)
        fallback_path = Path(scratch) / "fallback.ttf"
        previous.save(fallback_path)

        merged = Merger().merge([simple_path, fallback_path])
        try:
            merged.recalcTimestamp = False
            if metrics(merged) != metrics(simple) or set(merged.getBestCmap()) != simple_points | previous_points:
                raise ValueError("merged font changed metrics or lost glyphs")
            for name in licenses:
                if merged["name"].getName(name.nameID, name.platformID, name.platEncID, name.langID) is None:
                    merged["name"].names.append(name)
            merged.save(out)
        finally:
            merged.close()
    return simple_points, legacy


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--simple-font", type=Path, required=True)
    parser.add_argument("--previous-font", type=Path, required=True)
    parser.add_argument("--previous-hanzi", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, default=PICO_ASSETS)
    args = parser.parse_args()
    bitmaps = decode_pif4(args.previous_hanzi.read_bytes())
    args.output_dir.mkdir(parents=True, exist_ok=True)
    simple, legacy = merge_fonts(args.simple_font, args.previous_font, args.output_dir / "builtin.ttf")
    outlines = simple | legacy
    fallback = {point: record for point, record in bitmaps.items() if point not in outlines}
    (args.output_dir / "ui-hanzi.bin").write_bytes(encode_pif4(fallback))
    print(f"{len(simple)} Simple OS outlines, {len(legacy)} previous outlines, "
          f"{len(fallback)} bitmap fallbacks, {len(outlines | fallback.keys())} characters overall")


if __name__ == "__main__":
    main()
