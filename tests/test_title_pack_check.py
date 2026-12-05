"""build/title_pack_check: the stage renderer's validate_asset rules on packs.

Defect #99: a Realgam 0x7B object pack prepared before the inert-reflection
fix carried REFLECTION_BLEND on unlit batches, and the field load refused the
whole floor. The check must name the batch and the failing condition.
"""
import importlib.util
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CHECK = ROOT / "build" / "title_pack_check"
spec = importlib.util.spec_from_file_location("prepare_title", ROOT / "tools" / "prepare_title.py")
TITLE = importlib.util.module_from_spec(spec)
spec.loader.exec_module(TITLE)

CULL_BACK, VERTEX_COLOR, LIT, REFLECTION = 1, 32, 16, 8192


def pack(flags, texture2=0, blend=0.):
    vertex = (1., 2., 3., 0., 1., 0., .25, .75, 11, 22, 33, 255, 0, .25, .75)
    batches = [
        (0, 3, 0, CULL_BACK, 4, 0, 0, 0, *([1.] * 9), 50., 1., 1., 0, 0, 7, 7, 0, 3, 0, 0.),
        (3, 3, 0, flags, 4, 0, 0, 0, *([1.] * 9), 50., 1., 1., 0, 0, 7, 7, 0, 3, texture2, blend),
    ]
    texture = (8, 8, b"\x80" * 256, 1, 1)
    light = (4, 0, 1., 1., 1., 0., 0., 0., 0., 0., 0., 0., 1., 1., 0., 0.)
    bone = struct.pack("<12f", 1., 0., 0., 0., 0., 1., 0., 0., 0., 0., 1., 0.)
    material = struct.pack("<24f", 1., 1., 0., 0., 1., 1., 0., 0., 0., 1., 1., 1., *([0.] * 12))
    camera = struct.pack("<12f", 0., 0., 5., 0., 0., 0., 0., 45., .1, 100., 4 / 3, 0.)
    frame = bone + material * 2 + camera
    return TITLE.encode_pack(1, [vertex] * 6, batches, [texture, texture], [(0, 2, 1, 0)],
                             [light], frame * 2, fps=60., format_version=3)


@unittest.skipUnless(CHECK.exists(), "make build/title_pack_check first")
class TitlePackCheckTests(unittest.TestCase):
    def run_check(self, data):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "f07b_obj0.c3t"
            path.write_bytes(data)
            return subprocess.run([str(CHECK), str(path)], capture_output=True, text=True)

    def test_accepts_supported_materials(self):
        for flags, blend in ((CULL_BACK | VERTEX_COLOR, 0.), (CULL_BACK | LIT | REFLECTION, .5)):
            result = self.run_check(pack(flags, 1 if flags & REFLECTION else 0, blend))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn(": ok vertices=6 batches=2 textures=2", result.stdout)

    def test_names_unlit_reflection_batch(self):
        # The stale 0x7B batches: flags 0x2021, texture2_blend 0.
        result = self.run_check(pack(CULL_BACK | VERTEX_COLOR | REFLECTION, 1, 0.))
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("REJECTED: Unsupported title material or invalid geometry batch.", result.stdout)
        self.assertIn("batch 1:", result.stdout)
        self.assertNotIn("batch 0:", result.stdout)
        self.assertIn("flags=0x2021", result.stdout)
        self.assertIn("reason: reflection without lit", result.stdout)

    def test_reports_load_failure(self):
        result = self.run_check(b"C3T3" + bytes(60))
        self.assertEqual(result.returncode, 1)
        self.assertIn("LOAD FAILED", result.stdout)


if __name__ == "__main__":
    unittest.main()
