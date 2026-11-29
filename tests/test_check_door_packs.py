"""tools/check_door_packs.py on synthetic manifests; no original assets."""
import contextlib
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import check_door_packs as check

DOORS = [{"index": 5, "floor": 0x24}, {"index": 6, "floor": 0x24}, {"index": 9, "floor": 0x4B}]
MANIFEST = {"f024.c3d": {"floor": 0x24, "rows": 2, "models": ["f024_obj3.c3t"]},
            "f024.c3r": {"floor": 0x24, "rows": 1},
            "f04b.c3d": {"floor": 0x4B, "rows": 1, "models": []}}


class CheckDoorPacksTests(unittest.TestCase):
    def run_main(self, argv):
        with contextlib.redirect_stdout(io.StringIO()):
            return check.main(argv)

    def test_complete_card_passes(self):
        present = {"f024.c3d", "f024.c3r", "f024_obj3.c3t", "f04b.c3d"}
        self.assertEqual(check.missing_files(DOORS, MANIFEST, present), {})

    def test_floor_with_door_rows_and_no_door_table_fails(self):
        # Defect 67: Agate's door rows with no f024.c3d on the card.
        present = {"f024.c3r", "f024_obj3.c3t", "f04b.c3d"}
        self.assertEqual(check.missing_files(DOORS, MANIFEST, present), {0x24: ["f024.c3d"]})
        manifest = {name: row for name, row in MANIFEST.items() if name != "f04b.c3d"}
        self.assertEqual(check.missing_files(DOORS, manifest, present | {"f024.c3d"}),
                         {0x4B: ["<no door table built>"]})

    def test_missing_model_and_treasure_fail(self):
        present = {"f024.c3d", "f04b.c3d"}
        self.assertEqual(check.missing_files(DOORS, MANIFEST, present), {0x24: ["f024_obj3.c3t", "f024.c3r"]})

    def test_grouped_tree_and_listing(self):
        with tempfile.TemporaryDirectory() as directory:
            doors, boot = Path(directory) / "doors", Path(directory) / "boot"
            doors.mkdir()
            (doors / "area-doors.json").write_text(json.dumps(DOORS), encoding="utf-8")
            (doors / "door-packs.json").write_text(json.dumps(MANIFEST), encoding="utf-8")
            (boot / "packs" / "f024").mkdir(parents=True)
            for name in ("f024.c3d", "f024.c3r", "f024_obj3.c3t"):
                (boot / "packs" / "f024" / name).write_bytes(b"x")
            self.assertEqual(self.run_main(["--doors", str(doors), "--boot", str(boot)]), 1)
            (boot / "f04b.c3d").write_bytes(b"x")
            self.assertEqual(self.run_main(["--doors", str(doors), "--boot", str(boot)]), 0)
            listing = Path(directory) / "plan.txt"
            listing.write_text("boot files=4\nboot/f024.c3d -> packs/f024/f024.c3d\nf024.c3r\n"
                               "boot/f024_obj3.c3t\n/3ds/Colosseum3DS/boot/f04b.c3d\n", encoding="utf-8")
            self.assertEqual(self.run_main(["--doors", str(doors), "--listing", str(listing)]), 0)

    def test_stale_table_on_the_card_fails(self):
        # Defect 78: the card kept an older f041.c3d without model names.
        with tempfile.TemporaryDirectory() as directory:
            doors, boot = Path(directory) / "doors", Path(directory) / "boot"
            doors.mkdir()
            boot.mkdir()
            built = b"C3D1 with model names"
            manifest = {"f041.c3d": {"floor": 0x41, "rows": 1, "models": [],
                                     "sha256": hashlib.sha256(built).hexdigest()}}
            (doors / "area-doors.json").write_text(json.dumps([{"index": 0x53, "floor": 0x41}]), encoding="utf-8")
            (doors / "door-packs.json").write_text(json.dumps(manifest), encoding="utf-8")
            (boot / "f041.c3d").write_bytes(b"C3D1 older")
            self.assertEqual(check.stale_files(manifest, check.tree_files(boot)), {0x41: ["f041.c3d"]})
            self.assertEqual(self.run_main(["--doors", str(doors), "--boot", str(boot)]), 1)
            (boot / "f041.c3d").write_bytes(built)
            self.assertEqual(self.run_main(["--doors", str(doors), "--boot", str(boot)]), 0)
            listing = Path(directory) / "plan.txt"
            listing.write_text("boot/f041.c3d\n", encoding="utf-8")
            self.assertEqual(self.run_main(["--doors", str(doors), "--listing", str(listing)]), 0)


if __name__ == "__main__":
    unittest.main()
