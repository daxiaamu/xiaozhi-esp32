"""Extend NiceMCU's Noto 20px CBIN, checking all displayed fields in the HA catalog."""
import argparse
import hashlib
import json
import shutil
import struct
from pathlib import Path

BOARD = Path(__file__).resolve().parents[1]
COMPONENTS = BOARD.parents[2] / "managed_components"
NOTO = COMPONENTS / "78__xiaozhi-fonts"
SC = COMPONENTS / "lvgl__lvgl/tests/src/test_files/fonts/noto"
NAME = "font_noto_sans_common_20_4.bin"
BASE_HASH = "82f0d5e97e8423bd6d6ecd4d53e0aed742704565b1dcc21124f90658d7d4c40e"


def required_chars(root):
    catalog = json.loads((root / "catalog-full.json").read_bytes())["poems"]
    chars = set(" · /0123456789")
    lines = 0
    for entry in catalog:
        poem = json.loads((root / (entry["id"] + ".json")).read_bytes())
        if poem["id"] != entry["id"] or len(poem["lines"]) != entry["line_count"]:
            raise ValueError(entry["id"])
        for field in ("title", "author", "dynasty"):
            chars.update(poem[field])
        for line in poem["lines"]:
            lines += 1
            for field in ("text", "pinyin", "numeric"):
                chars.update(line[field])
    print(f"{len(catalog)} poems, {lines} lines, {len(chars)} characters")
    return set(map(ord, chars))


def align(data):
    data.extend(bytes(-len(data) % 4))


def extend(required):
    from PIL import ImageFont

    # Keep every original glyph ID, bitmap, bearing and kerning pair intact.
    src = (NOTO / "cbin" / NAME).read_bytes()
    if hashlib.sha256(src).hexdigest() != BASE_HASH:
        raise ValueError("Unexpected base CBIN. Review layout and kerning before regenerating.")
    codes = json.loads((NOTO / "charsets/common.json").read_bytes())["codepoints"]
    ids = {cp: i for i, cp in enumerate(codes, 1)}
    dsc = struct.unpack_from("<I", src, 24)[0]
    bitmap, glyphs, cmap, kern = [dsc + i for i in struct.unpack_from("<4I", src, dsc)]
    pairs, left, right = [kern + i for i in struct.unpack_from("<3I", src, kern)]
    count = len(ids) + 1
    if cmap - glyphs != (count+1)*16 or any(src[cmap-16:cmap]) or pairs != kern + 16:
        raise ValueError("Unexpected descriptor layout")
    pixels = bytearray(src[bitmap:glyphs])
    records = bytearray(src[glyphs:cmap-16])  # Move the zero sentinel to the new end.
    font = ImageFont.truetype(str(SC / "NotoSansSC-Regular.ttf"), 20)
    tofu = bytes(font.getmask("\U0010ffff", mode="L"))
    for cp in sorted((required | set(range(0x4e00, 0xa000))) - ids.keys()):
        ch = chr(cp)
        mask, (x, y) = font.getmask2(ch, mode="L", anchor="ls")
        if not mask.getbbox() or bytes(mask) == tofu:
            continue
        # LVGL plain 4 bpp packs the high nibble first, with no row padding.
        a, b, r, bottom = mask.getbbox()
        mask = mask.crop((a, b, r, bottom))
        w, h = mask.size
        raw = bytes(mask) + b"\0"
        packed = bytes((raw[i] & 240) | (raw[i+1] >> 4) for i in range(0, w*h, 2))
        if not any(packed) or y+b < -20 or y+bottom > 11:
            raise ValueError(f"Bad bitmap or baseline: {ch}")
        ids[cp] = len(ids) + 1
        records.extend(struct.pack("<IIHHhh", len(pixels), round(font.getlength(ch)*16),
                                   w, h, x+a, -y-bottom))
        pixels.extend(packed)
    missing = required - ids.keys()
    if missing:
        raise ValueError("Missing: " + "".join(map(chr, sorted(missing))))

    # Kern class 0 is neutral. Both tables must cover every added ID.
    result = bytearray(src[:left])
    for table, offset in ((left, 4), (right, 8)):
        struct.pack_into("<I", result, kern+offset, len(result)-kern)
        result.extend(src[table:table+count])
        result.extend(bytes(len(ids)+1-count))
        align(result)
    records.extend(bytes(16))
    for field, data in ((0, pixels), (4, records)):
        struct.pack_into("<I", result, dsc+field, len(result)-dsc)
        result.extend(data)
        align(result)

    # One LVGL SPARSE_FULL map. Sorted Unicode offsets map to unchanged original
    # IDs or appended IDs, including gaps in the original FORMAT0_FULL ranges.
    keys = sorted(ids)
    n = len(keys)
    flags = struct.unpack_from("<H", src, dsc+18)[0]
    struct.pack_into("<H", result, dsc+18, (flags & ~0x1ff) | 1)
    struct.pack_into("<I", result, dsc+8, len(result)-dsc)
    result.extend(struct.pack("<IHHIIHBx", keys[0], keys[-1]-keys[0]+1, 1,
                              20, 20+2*n, n, 1))
    result.extend(struct.pack(f"<{n}H", *(cp-keys[0] for cp in keys)))
    result.extend(struct.pack(f"<{n}H", *(ids[cp]-1 for cp in keys)))
    print(f"Added {n-len(codes)} glyphs, {n} total. CBIN size {len(result)} bytes")
    return result


def check(font, required):
    dsc = struct.unpack_from("<I", font, 24)[0]
    bitmap, glyphs, cmap, kern = [dsc+i for i in struct.unpack_from("<4I", font, dsc)]
    first, span, start, uc, offsets, n, kind = struct.unpack_from("<IHHIIHBx", font, cmap)
    if kind != 1 or glyphs + (n+2)*16 != cmap:
        raise ValueError("Unexpected CBIN map")
    codes = struct.unpack_from(f"<{n}H", font, cmap+uc)
    ids = struct.unpack_from(f"<{n}H", font, cmap+offsets)
    if sorted(set(codes)) != list(codes) or max(codes) >= span or sorted(ids) != list(range(n)):
        raise ValueError("Invalid codepoint or glyph ID table")
    seen = set()
    for cp, gid in zip(codes, ids):
        offset, advance, w, h, _, _ = struct.unpack_from("<IIHHhh", font, glyphs+(gid+start)*16)
        end = bitmap+offset+(w*h+1)//2
        if end > glyphs:
            raise ValueError("Invalid glyph offset")
        if advance and (chr(cp+first).isspace() or any(font[bitmap+offset:end])):
            seen.add(cp+first)
    if required - seen:
        raise ValueError("Absent/empty glyphs: " + "".join(map(chr, sorted(required-seen))))
    print("All catalog characters and regression samples have glyphs.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("public", type=Path)
    parser.add_argument("--check", action="store_true", help="Check existing font without Pillow")
    args = parser.parse_args()
    needed = required_chars(args.public) | set(map(ord, "莫使金樽空对月谑馔ǘǚǜ㸌"))
    output = BOARD / "assets" / NAME
    data = output.read_bytes() if args.check else extend(needed)
    check(data, needed)
    if not args.check:
        output.write_bytes(data)
        shutil.copyfile(SC / "OFL.txt", BOARD / "assets/NOTO-OFL.txt")
