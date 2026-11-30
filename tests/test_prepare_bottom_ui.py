import importlib.util
from pathlib import Path
import struct
import sys
import unittest

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
spec = importlib.util.spec_from_file_location("prepare_bottom_ui", TOOLS / "prepare_bottom_ui.py")
ui = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ui)


class BottomUiPreparationTests(unittest.TestCase):
    def texture(self, fmt, payload):
        header = bytearray(128)
        struct.pack_into(">HH", header, 0, 4, 4)
        struct.pack_into(">I", header, 8, fmt)
        struct.pack_into(">I", header, 40, 128)
        return bytes(header) + payload

    def test_original_rgb5a3_alpha_and_opaque_modes(self):
        values = [0xFC00, 0x83E0, 0x801F, 0x3F00] + [0] * 12
        w, h, pixels = ui.decode_texture(self.texture(0x90, struct.pack(">16H", *values)))
        self.assertEqual((w, h), (4, 4))
        self.assertEqual(pixels[:16], bytes((255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 0, 0, 109)))

    def test_rgba8_plane_order(self):
        _, _, pixels = ui.decode_texture(self.texture(0x45, bytes((128, 10)) * 16 + bytes((20, 30)) * 16))
        self.assertEqual(pixels[:4], bytes((10, 20, 30, 128)))

    def test_texture_rejects_bad_formats_offsets_and_extents(self):
        good = self.texture(0x90, bytes(32))
        for candidate in (b"", good[:-1], good + b"\0", self.texture(0x42, bytes(32))):
            with self.assertRaises(ValueError):
                ui.decode_texture(candidate)
        corrupt = bytearray(good)
        struct.pack_into(">I", corrupt, 40, 0xFFFFFFFF)
        with self.assertRaises(ValueError):
            ui.decode_texture(corrupt)

    def test_crop_preserves_top_down_rows(self):
        image = 4, 4, bytes(range(64))
        self.assertEqual(ui.crop(image, (1, 1, 2, 2)), (2, 2, bytes(range(20, 28)) + bytes(range(36, 44))))
        for rect in ((-1, 0, 1, 1), (3, 3, 2, 2), (0, 0, 0, 2)):
            with self.assertRaises(ValueError):
                ui.crop(image, rect)

    def test_pack_counts_dimensions_and_glyph_bounds(self):
        sprites = [(8, 8, bytes(256))] * 14
        glyphs = [(8, bytes(256))] * 95
        data = ui.encode_pack(sprites, glyphs)
        self.assertEqual(data[:4], b"C3UI")
        self.assertEqual(struct.unpack_from("<IIIII", data, 4), (4, len(data), 14, 95, 0))
        for bad_sprites, bad_glyphs in ((sprites[:-1], glyphs), (sprites, glyphs[:-1]), (sprites, [(17, bytes(256))] * 95)):
            with self.assertRaises(ValueError):
                ui.encode_pack(bad_sprites, bad_glyphs)
        # Version 3: non-ASCII glyphs follow the ASCII table, sorted by code.
        extra = [(0xE9, (7, bytes(256))), (0x2642, (8, bytes(256)))]
        data = ui.encode_pack(sprites, glyphs, extra)
        self.assertEqual(struct.unpack_from("<IIIII", data, 4), (4, len(data), 14, 95, 2))
        table = 32 + 16 * 14 + 8 * 95
        self.assertEqual(struct.unpack_from("<II", data, table), (0xE9, 7))
        self.assertEqual(struct.unpack_from("<II", data, table + 16), (0x2642, 8))
        with self.assertRaises(ValueError):
            ui.encode_pack(sprites, glyphs, [(0x41, (7, bytes(256)))])

    def test_ball_sprite_follows_the_original_ten(self):
        self.assertEqual(len(ui.SPRITES), 11)
        self.assertEqual(ui.SPRITES[10], ("common.fsys", 0x00EE1200, (198, 4, 16, 16)))

    def test_talk_window_sprites_come_from_the_dol_at_half_size(self):
        self.assertEqual(ui.DOL_SPRITES, ((0x803156E0, (32, 63, 18, 19)), (0x803254E0, (2, 2, 151, 83)),
                                          (0x803254E0, (155, 1, 30, 23))))
        # 3x1: an opaque red and a transparent texel average to red at half
        # coverage; the odd column averages with nothing.
        image = 3, 1, bytes((255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255))
        self.assertEqual(ui.half_size(image), (2, 1, bytes((255, 0, 0, 64, 0, 0, 255, 64))))

    def test_dol_section_mapping_rejects_outside_and_truncated(self):
        dol = bytearray(512)
        struct.pack_into(">I", dol, 0, 256)
        struct.pack_into(">I", dol, 0x48, 0x80000000)
        struct.pack_into(">I", dol, 0x90, 256)
        self.assertEqual(ui.dol_offset(dol, 0x80000010), 272)
        with self.assertRaises(ValueError):
            ui.dol_offset(dol, 0x80000100)
        with self.assertRaises(ValueError):
            ui.dol_offset(dol[:-1], 0x80000010)

    @staticmethod
    def font_file(glyphs):
        """A font-0 file: FontFileHeader, FontBank, GlyphEntry rows, I4 pixels."""
        rows, pixels = bytearray(), bytearray()
        for code, fill in glyphs:
            rows += struct.pack(">HBBI", code, 2, 22, len(pixels))
            pixels += bytes((fill,)) * 22
        bank = struct.pack(">HHI", len(glyphs), 0, 16 + len(rows)) + bytes(8)
        return struct.pack(">HBBI", 0, 22, 22, 0) + bank + rows + pixels

    def test_font_bank_rows_and_bounds(self):
        font = self.font_file([(0x41, 0xFF), (0x2605, 0x11)])
        rows = list(ui.font_bank_glyphs(font, 0, 2))
        self.assertEqual([row[1] for row in rows], [0x41, 0x2605])
        with self.assertRaises(ValueError):
            list(ui.font_bank_glyphs(font, 0, 3))
        with self.assertRaises(ValueError):
            list(ui.font_bank_glyphs(font[:-1], 0, 2))

    def test_later_banks_add_codes_but_never_replace(self):
        # gs_msg.c walks font 0's banks in GSmsgFontOpen order: the second
        # DOL bank supplies the star and wave dash the first lacks (#72).
        first = self.font_file([(code, 0xFF) for code in range(32, 127)])
        second = self.font_file([(0x20, 0x00), (0x2605, 0x77), (0xFF5E, 0x33)])
        original = ui.font0_glyphs
        ui.font0_glyphs = lambda dol, archives: (row for data in (first, second) for row in ui.font_bank_glyphs(
            data, 0, struct.unpack_from(">H", data, 8)[0]))
        try:
            ascii_glyphs, extra = ui.extract_font(b"", {})
        finally:
            ui.font0_glyphs = original
        self.assertEqual([code for code, _ in extra], [0x2605, 0xFF5E])
        self.assertTrue(any(ascii_glyphs[0][1]))
        self.assertEqual(ui.FONT0_BANKS, ((0x8027A500, 408), (0x802BD260, 59)))
        self.assertEqual({row[3] for row in ui.FLOOR_GLYPHS}, {0x266A, 0x25A1})


if __name__ == "__main__":
    unittest.main()
