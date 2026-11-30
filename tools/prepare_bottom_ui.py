#!/usr/bin/env python3
"""Prepare original GC6E01 UI artwork and ASCII font for the 320x240 screen.

Pure Python; no new packages. Inputs and outputs remain private. This is a
reflow of original art, not execution of the original GameCube window engine.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from prepare_boot_media import MAIN_DOL_SHA1
from prepare_game_menu import read_member
from prepare_model import check_output

PROFILES = {
    "common.fsys": (743136, "f83b73c524498c1ec3ea1c04d06d391bcd6ca7e1ddd318fa33bcca0d6cf5b19a"),
    "fight_common.fsys": (194144, "3e01ba0812dabe1b99739a1c670765f9834a7d9e14d3ef5b1cdf3002e2de7bda"),
    "topmenu.fsys": (926208, "4b27263e182b3b2f0f9ce7ba0ea042cc365d718b966d641272265f3faa6e2da9"),
    "D2_magma_2.fsys": (2390848, "c26a90a8ff4b6dfc65a98cb64eeb1fc04db9c221d3169e6bcbba0ea0e0501081"),
    "M3_out.fsys": (1818336, "f3b2afbeca0f9d37f83c0795ba62db7853d96afdb8df5d8976f23d78ad1c5dbb"),
}
# C3_UI_* order. Crops are from actual GS texture atlases, measured in texels.
SPRITES = (
    ("topmenu.fsys", 0x06DA1200, (0, 0, 268, 244)),
    ("topmenu.fsys", 0x06DA1200, (0, 252, 268, 244)),
    ("topmenu.fsys", 0x06DA1200, (0, 504, 210, 60)),
    ("topmenu.fsys", 0x0C5D1200, (3, 59, 138, 43)),
    ("topmenu.fsys", 0x0C5D1200, (151, 83, 69, 49)),
    ("topmenu.fsys", 0x03041200, (0, 91, 267, 31)),
    ("fight_common.fsys", 0x00EC1200, (61, 7, 163, 49)),
    ("common.fsys", 0x00EE1200, (128, 74, 91, 47)),
    ("common.fsys", 0x01E11200, (0, 0, 144, 118)),
    ("common.fsys", 0x00EE1200, (213, 204, 33, 32)),
    # C3_UI_BALL (pack version 2): the small shaded red/white Poke Ball beside
    # the dark and grey party balls in the same atlas; the top-screen loading
    # indicator spins it.
    ("common.fsys", 0x00EE1200, (198, 4, 16, 16)),
)
# Version 4 appends the field talk window's art (C3_UI_TALK_ARROW,
# C3_UI_CHOICE_FRAME, C3_UI_CHOICE_CURSOR), stored at half size for the
# top screen's half-scale menu space. These textures are not in an archive:
# menuInit registers GS textures that live in main.dol (menu.c), as
# (address, crop). 0x031A1200 at 0x803156E0 is 156x103 RGBA8; window sprite
# 0xB9 is the bobbing next-page arrow fn_800FC7E0 draws at a KeyWait.
# 0x06221200 at 0x803254E0 is 186x87 RGBA8; sprites 0x156 and 0x157 are the
# frame and cursor of the field Yes/No window (menu 0x12). Its fill, sprite
# 0x155, is a solid black swatch the runtime draws as a black rectangle.
DOL_SPRITES = (
    (0x803156E0, (32, 63, 18, 19)),
    (0x803254E0, (2, 2, 151, 83)),
    (0x803254E0, (155, 1, 30, 23)),
)
# Version 3 appends the font's non-ASCII glyphs (Latin-1 letters, symbols,
# kana, full-width forms) as a code-sorted table after the ASCII font.
PACK_VERSION = 4


def decode_texture(data):
    if len(data) < 128:
        raise ValueError("Truncated GS texture")
    width, height = struct.unpack_from(">HH", data)
    fmt, offset = struct.unpack_from(">I", data, 8)[0], struct.unpack_from(">I", data, 40)[0]
    if not 1 <= width <= 1024 or not 1 <= height <= 1024 or fmt not in (0x90, 0x45, 0xB0) or offset != 128:
        raise ValueError("Unsupported GS UI texture")
    if fmt == 0xB0:  # GS 0xB0 -> GX_CMPR: four 4x4 DXT1 blocks per 8x8 tile.
        required = ((width + 7) // 8) * ((height + 7) // 8) * 32
        if offset + required != len(data):
            raise ValueError("CMPR texture payload length mismatch")
        out = bytearray(width * height * 4)
        def rgb565(v):
            return ((v >> 11) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31, 255)
        for ty in range(0, height, 8):
            for tx in range(0, width, 8):
                for block in range(4):
                    c0, c1, indices = struct.unpack_from(">HHI", data, offset)
                    offset += 8
                    a, b = rgb565(c0), rgb565(c1)
                    colors = [a, b]
                    if c0 > c1:
                        colors += [tuple((2*a[k]+b[k])//3 for k in range(3))+(255,), tuple((a[k]+2*b[k])//3 for k in range(3))+(255,)]
                    else:
                        colors += [tuple((a[k]+b[k])//2 for k in range(3))+(255,), (0, 0, 0, 0)]
                    for yy in range(4):
                        for xx in range(4):
                            x, y = tx + (block % 2)*4 + xx, ty + (block // 2)*4 + yy
                            if x < width and y < height:
                                pos = (y*width+x)*4
                                out[pos:pos+4] = bytes(colors[(indices >> (30-2*(yy*4+xx))) & 3])
        return width, height, bytes(out)
    tile_bytes = 32 if fmt == 0x90 else 64
    required = ((width + 3) // 4) * ((height + 3) // 4) * tile_bytes
    if offset + required != len(data):
        raise ValueError("GS texture payload length mismatch")
    out = bytearray(width * height * 4)
    for ty in range(0, height, 4):
        for tx in range(0, width, 4):
            tile = data[offset:offset + tile_bytes]
            offset += tile_bytes
            for yy in range(4):
                for xx in range(4):
                    i = yy * 4 + xx
                    if fmt == 0x90:  # GS 0x90 -> GX_RGB5A3 (gs_texture.c)
                        v = struct.unpack_from(">H", tile, i * 2)[0]
                        if v & 0x8000:
                            rgba = (((v >> 10) & 31) * 255 // 31, ((v >> 5) & 31) * 255 // 31, (v & 31) * 255 // 31, 255)
                        else:
                            rgba = (((v >> 8) & 15) * 17, ((v >> 4) & 15) * 17, (v & 15) * 17, ((v >> 12) & 7) * 255 // 7)
                    else:  # GS 0x45 -> GX_RGBA8, AR and GB tile planes
                        rgba = (tile[i * 2 + 1], tile[32 + i * 2], tile[33 + i * 2], tile[i * 2])
                    if tx + xx < width and ty + yy < height:
                        pos = ((ty + yy) * width + tx + xx) * 4
                        out[pos:pos + 4] = bytes(rgba)
    return width, height, bytes(out)


def crop(image, rect):
    width, height, data = image
    x, y, w, h = rect
    if x < 0 or y < 0 or w < 1 or h < 1 or x + w > width or y + h > height:
        raise ValueError("UI crop exceeds atlas")
    return w, h, b"".join(data[((y + row) * width + x) * 4:((y + row) * width + x + w) * 4] for row in range(h))


def half_size(image):
    """2x2 area average weighted by alpha; texels past an odd edge count as
    transparent. Returns straight RGBA like the other sprites."""
    width, height, data = image
    w, h = (width + 1) // 2, (height + 1) // 2
    out = bytearray(w * h * 4)
    for y in range(h):
        for x in range(w):
            acc = [0, 0, 0, 0]
            for dy in range(2):
                for dx in range(2):
                    sx, sy = x * 2 + dx, y * 2 + dy
                    if sx < width and sy < height:
                        p = data[(sy * width + sx) * 4:(sy * width + sx) * 4 + 4]
                        for k in range(3):
                            acc[k] += p[k] * p[3]
                        acc[3] += p[3]
            pos = (y * w + x) * 4
            if acc[3]:
                out[pos:pos + 3] = bytes((acc[k] + acc[3] // 2) // acc[3] for k in range(3))
            out[pos + 3] = (acc[3] + 2) // 4
    return w, h, bytes(out)


def dol_texture(dol, address):
    """A GS texture stored in main.dol (header as decode_texture reads)."""
    offset = dol_offset(dol, address)
    width, height = struct.unpack_from(">HH", dol, offset)
    fmt = struct.unpack_from(">I", dol, offset + 8)[0]
    if fmt != 0x45:
        raise ValueError("Unexpected DOL UI texture format")
    size = 128 + ((width + 3) // 4) * ((height + 3) // 4) * 64
    return decode_texture(dol[offset:offset + size])


def dol_offset(data, address):
    if len(data) < 256:
        raise ValueError("Truncated DOL")
    for i in range(18):
        offset, start, size = (struct.unpack_from(">I", data, base + i * 4)[0] for base in (0, 0x48, 0x90))
        if start <= address < start + size:
            result = offset + address - start
            if offset + size > len(data):
                raise ValueError("Truncated DOL section")
            return result
    raise ValueError("Font address is not mapped")


# Font 0's banks in GSmsgFontOpen order. main.c opens 0x8027A500 (ASCII,
# accents, kana, full-width forms) and then 0x802BD260, whose font-0 bank
# (the star in P*DA, the wave dash, ellipsis, a few kanji) GSmsgFontOpen
# chains behind the first; gs_msg.c's glyph lookup walks the banks in that
# order, so a code in both comes from the first.
FONT0_BANKS = ((0x8027A500, 408), (0x802BD260, 59))
# floorReadFontPostFunc chains a floor's own font file (an archive member)
# behind those while the floor is loaded. Two English lines need a glyph that
# only a floor font holds; each code has one definition on the whole disc, so
# the pack carries it for every floor: the note in the KIDS GRID song
# (D2_magma_2) and the box in the BERRY line (M3_out).
FLOOR_GLYPHS = (("D2_magma_2.fsys", 0x02850C00, 3, 0x266A), ("M3_out.fsys", 0x01E90C00, 36, 0x25A1))


def font_bank_glyphs(data, base, expected):
    font_id, width, height, _ = struct.unpack_from(">HBBI", data, base)
    bank = base + 8
    count = struct.unpack_from(">H", data, bank)[0]
    pixels = struct.unpack_from(">I", data, bank + 4)[0]
    if (font_id, width, height, count) != (0, 22, 22, expected):
        raise ValueError("Original main font header differs")
    for i in range(count):
        code, w, h, packed = struct.unpack_from(">HBBI", data, bank + 16 + i * 8)
        bearing = struct.unpack("b", bytes((packed >> 24,)))[0]
        offset = bank + pixels + (packed & 0xFFFFFF)
        stride = (w + 1) // 2
        if not 1 <= w <= 22 or h != 22 or bearing < 0 or bearing + h > 48 or offset + stride * h > len(data):
            raise ValueError("Original glyph exceeds bounds")
        yield data, code, w, bearing, offset, stride, h


def font0_glyphs(dol, archives):
    for address, expected in FONT0_BANKS:
        yield from font_bank_glyphs(dol, dol_offset(dol, address), expected)
    for name, member, expected, wanted in FLOOR_GLYPHS:
        font = read_member(archives[name], member, 65536)
        found = [g for g in font_bank_glyphs(font, 0, expected) if g[1] == wanted]
        if len(found) != 1:
            raise ValueError("Floor font lacks its glyph: " + name)
        yield found[0]


def extract_font(dol, archives):
    # gs_msg.c FontFileHeader / FontBank / GlyphEntry and fn_800FD69C
    # establish dimensions, bearing and linear I4.
    glyphs, extra = {}, {}
    for data, code, w, bearing, offset, stride, h in font0_glyphs(dol, archives):
        if code in glyphs or code in extra:
            continue
        # Area-average 2x2 coverage. Preserve original advance and top bearing
        # at half GameCube resolution, with one native pixel letter spacing.
        out = bytearray(256)
        for y in range(16):
            for x in range(16):
                total = 0
                for dy in range(2):
                    sy = y * 2 + dy - bearing
                    for dx in range(2):
                        sx = x * 2 + dx
                        if 0 <= sx < w and 0 <= sy < h:
                            value = data[offset + sy * stride + sx // 2]
                            total += ((value & 15) if sx & 1 else value >> 4) * 17
                out[y * 16 + x] = (total + 2) // 4
        (glyphs if 32 <= code <= 126 else extra)[code] = ((w + 1) // 2 + 1, bytes(out))
    # The source has no curly braces. Current text packs use reviewed ASCII;
    # unknown printable punctuation is explicitly represented by source '?'.
    for code in (123, 125):
        if code not in glyphs and 63 in glyphs:
            glyphs[code] = glyphs[63]
    if len(glyphs) != 95:
        raise ValueError("Original printable ASCII font is incomplete")
    return [glyphs[code] for code in range(32, 127)], sorted(extra.items())


def encode_pack(sprites, glyphs, extra=()):
    if len(sprites) != len(SPRITES) + len(DOL_SPRITES) or len(glyphs) != 95:
        raise ValueError("Unexpected UI resource count")
    start = 32 + 16 * len(sprites) + 8 * len(glyphs) + 16 * len(extra)
    table, font_table, extra_table, payload = bytearray(), bytearray(), bytearray(), bytearray()
    for w, h, pixels in sprites:
        if not 8 <= w <= 512 or not 8 <= h <= 512 or len(pixels) != w * h * 4:
            raise ValueError("Invalid UI sprite")
        table.extend(struct.pack("<IIII", w, h, start + len(payload), len(pixels)))
        payload.extend(pixels)
    for advance, pixels in glyphs:
        if not 1 <= advance <= 16 or len(pixels) != 256:
            raise ValueError("Invalid UI glyph")
        font_table.extend(struct.pack("<II", advance, start + len(payload)))
        payload.extend(pixels)
    for code, (advance, pixels) in extra:
        if not 127 <= code <= 0xFFFF or not 1 <= advance <= 16 or len(pixels) != 256:
            raise ValueError("Invalid UI glyph")
        extra_table.extend(struct.pack("<IIII", code, advance, start + len(payload), 0))
        payload.extend(pixels)
    size = start + len(payload)
    if size > 1024 * 1024:
        raise ValueError("UI pack exceeds memory budget")
    return (struct.pack("<4s7I", b"C3UI", PACK_VERSION, size, len(sprites), 95, len(extra), 0, 0)
            + table + font_table + extra_table + payload)


def prepare(main_dol, files):
    main_dol, files = Path(main_dol), Path(files)
    if main_dol.is_symlink() or main_dol.stat().st_size != 3779808:
        raise ValueError("Unexpected main.dol path or size")
    dol = main_dol.read_bytes()
    if hashlib.sha1(dol).hexdigest() != MAIN_DOL_SHA1:
        raise ValueError("Expected pinned GC6E01 revision 0 main.dol")
    archives, provenance, images = {}, {}, {}
    for name, (size, digest) in PROFILES.items():
        path = files / name
        if path.is_symlink() or path.stat().st_size != size:
            raise ValueError("Unexpected archive path or size: " + name)
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError("Archive differs from reviewed GC6E01 source: " + name)
        archives[name] = data
        provenance[name] = digest
    sprites = []
    for name, member, rect in SPRITES:
        key = name, member
        if key not in images:
            images[key] = decode_texture(read_member(archives[name], member, 1024 * 1024))
        sprites.append(crop(images[key], rect))
    for address, rect in DOL_SPRITES:
        if address not in images:
            images[address] = dol_texture(dol, address)
        sprites.append(half_size(crop(images[address], rect)))
    ascii_glyphs, extra = extract_font(dol, archives)
    data = encode_pack(sprites, ascii_glyphs, extra)
    return data, {"format": "C3UI", "version": PACK_VERSION, "main_dol_sha1": MAIN_DOL_SHA1,
        "archives": provenance, "sprites": [{"archive": n, "member": hex(m), "crop": r} for n, m, r in SPRITES] +
            [{"main_dol": hex(a), "crop": r, "scale": "half, 2x2 alpha-weighted average"} for a, r in DOL_SPRITES],
        "font": {"address": "0x8027A500", "id": 0, "characters": "ASCII 32..126 (absent source braces display '?') plus %d non-ASCII glyphs from font 0's DOL banks and two floor fonts" % len(extra), "resampling": "2x2 area average; original top bearing and half-width advance plus 1px spacing"},
        "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data),
        "scope": "Original art/font with native 320x240 layout. GS window animations are not ported."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--main-dol", type=Path, required=True)
    parser.add_argument("--files", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        output = check_output(args.output)
        data, manifest = prepare(args.main_dol, args.files)
        output.parent.mkdir(parents=True, exist_ok=True)
        with output.open("xb") as stream:
            stream.write(data)
        with output.with_suffix(output.suffix + ".json").open("x") as stream:
            json.dump(manifest, stream, indent=2)
            stream.write("\n")
        print("Prepared original bottom-screen UI: %d bytes -> %s" % (len(data), output))
    except (ValueError, OSError, struct.error) as error:
        parser.exit(1, "UI preparation failed: %s\n" % error)


if __name__ == "__main__":
    main()
