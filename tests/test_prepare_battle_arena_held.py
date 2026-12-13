"""Battle arena doors rest where the floor's init script poses them (DEFECTS #112)."""
import sys
from pathlib import Path
import types
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
try:
    import prepare_battle_stages as stages
except ImportError as error:  # numpy or Pillow missing
    raise unittest.SkipTest(str(error))

COLOSSEUM = 0xE3  # D4_casino_colo_bf
ENDS = [[19., 19., 59., 39.], [19., 19., 59., 39.], [400.], [], [400.], [], [19., 19.]]


class Geometry:
    """Records the schedules build_arena asks for."""
    def __init__(self):
        self.calls = []

    def split_static(self, meshes, clip, frames):
        return meshes[:1], meshes[1:]

    def bake_mesh(self, mesh, clip, frame):
        return mesh

    def prepare_pack_set(self, items, schedules, fps, cameras, lights, digest, output, prefix, format_version):
        self.calls.append((list(items), schedules, len(cameras)))
        (output / (prefix + "0.c3t")).write_bytes(b"pack")
        return [{"file": prefix + "0.c3t"}]


def build(output, field):
    loaded = [(i, types.SimpleNamespace(ends=ends, instances=[]), ["m%da" % i, "m%db" % i], ends[0] if ends else 0)
              for i, ends in enumerate(ENDS)]
    owner = types.SimpleNamespace(geometry=Geometry(), output=output,
                                  finish_pack=lambda pack: dict(pack, repacked_bytes=1))
    held = stages.arena_held(field, ENDS)
    levels = {i: "held" if i in held else "full" for i, ends in enumerate(ENDS) if ends}
    packs, models = stages.Run.build_arena(owner, 38, loaded, levels, [0.] * 12, [], '', held)
    return owner.geometry.calls, packs, models


class ArenaHeldTests(unittest.TestCase):
    def setUp(self):
        import tempfile
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.output = Path(self.directory.name)

    def test_colosseum_doors_hold_the_scripted_pose(self):
        calls, packs, models = build(self.output, COLOSSEUM)
        schedules = {tuple(items): schedule for items, schedule, _ in calls}
        self.assertEqual(schedules[("m0a", "m0b")], [(3, [39.], False)])
        self.assertEqual(schedules[("m1a", "m1b")], [(3, [39.], False)])
        self.assertEqual(schedules[("m6a", "m6b")], [(1, [19.], False)])
        # Scenery keeps looping clip 0, and no door mesh leaks into another pack.
        for scenery in (2, 4):
            (clip, frames, loop), = schedules[("m%db" % scenery,)]
            self.assertEqual((clip, loop), (0, True))
            self.assertGreater(len(frames), 1)
        pooled = calls[0][0]
        self.assertFalse([m for m in pooled if m[1] in "016"])
        self.assertEqual([p["sampling"] for p in packs].count("held"), 3)

    def test_other_floors_are_unchanged(self):
        self.assertEqual(stages.arena_held(0xDE, ENDS), {})
        calls, packs, _ = build(self.output, 0xDE)
        self.assertNotIn("held", [p["sampling"] for p in packs])
        self.assertTrue(all(clip == 0 and loop for _, schedule, _ in calls for clip, _, loop in schedule))

    def test_missing_clip_is_an_error(self):
        with self.assertRaisesRegex(ValueError, "no model 0 clip 3"):
            stages.arena_held(COLOSSEUM, [[19.]] + ENDS[1:])


if __name__ == "__main__":
    unittest.main()
