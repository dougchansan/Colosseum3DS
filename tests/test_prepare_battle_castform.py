"""Castform's weather forms in the 3D battle index (Forecast)."""
import struct
import sys
from pathlib import Path
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
try:
    import prepare_battle_stages as stages
except ImportError as error:  # numpy or Pillow missing
    raise unittest.SkipTest(str(error))


def model(name):
    return {"file": name, "entry_clip": [0] * 17, "kind": 0}


class CastformForms(unittest.TestCase):
    def test_index_rows_go_on_past_the_species(self):
        data = stages.encode_index({385: 0, 414: 1, 415: 2, 416: 3}, {1: 4}, {0: "floor.c3b"},
                                   [model("pkx%d.c3t" % i) for i in range(5)])
        magic, version, species, trainers, floors, models, species_at, trainer_at, floor_at, model_at = \
            struct.unpack_from("<4s9I", data)
        self.assertEqual((magic, version, species, trainers, floors, models),
                         (b"C3BN", 2, 417, stages.TRAINER_COUNT, stages.FLOOR_COUNT, 5))
        self.assertGreaterEqual(trainer_at, species_at + 2 * species)
        rows = struct.unpack_from("<%dH" % species, data, species_at)
        self.assertEqual({i: m for i, m in enumerate(rows) if m != 0xFFFF}, {385: 0, 414: 1, 415: 2, 416: 3})
        trainer_rows = struct.unpack_from("<%dH" % trainers, data, trainer_at)
        self.assertEqual({i: m for i, m in enumerate(trainer_rows) if m != 0xFFFF}, {1: 4})
        self.assertEqual(data[floor_at:floor_at + 10], b"floor.c3b\0")
        self.assertEqual(len(data), model_at + 5 * stages.MODEL_RECORD)

    def test_a_form_is_its_own_pkx_row(self):
        class Rel:
            def __init__(self, data):
                pass

            def count(self, kind):
                return 0

            def row(self, kind, index):
                self_row = bytearray(0x40)
                struct.pack_into(">I", self_row, 0x2C, index + 1000)
                return bytes(self_row)

        def extent(data, at, size):
            if data == b"common":
                return bytes(size)
            return struct.pack(">III", 7, (at - stages.PKX_TABLE) // 12, 0)

        with mock.patch.multiple(stages, Rel=Rel, rel_data=lambda data, n: b"common",
                                 archive_names=lambda toc: {7: "archive"}, extent=extent):
            species = stages.sources(b"", b"dol", b"")[2]
            self.assertEqual([species(i)["pkx"] for i in (385, 413, 414, 415, 416)], [1385, 1413, 414, 415, 416])
            self.assertEqual(species(415)["resource"], 415)


if __name__ == "__main__":
    unittest.main()