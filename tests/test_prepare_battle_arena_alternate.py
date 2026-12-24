"""Pyrite's arena loops the clip its init script picks by story flags (DEFECTS #113)."""
import struct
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

PYRITE = 0xCD  # M2_out_bf
# Model 0 (0D931000): a 4-frame clip 0 and a long clip 1, as the original's.
ENDS = [[4., 300.], [300.], [], [400.]]


class Geometry:
    """Records the schedules build_arena asks for."""
    def __init__(self):
        self.calls = []

    def split_static(self, meshes, clip, frames):
        return meshes[:1], meshes[1:]

    def bake_mesh(self, mesh, clip, frame):
        return mesh

    def prepare_pack_set(self, items, schedules, fps, cameras, lights, digest, output, prefix, format_version):
        self.calls.append((list(items), schedules, fps, len(cameras)))
        (output / (prefix + "0.c3t")).write_bytes(b"pack")
        return [{"file": prefix + "0.c3t"}]


def build(output, field):
    loaded = [(i, types.SimpleNamespace(ends=ends, instances=[]), ["m%da" % i, "m%db" % i], ends[0] if ends else 0)
              for i, ends in enumerate(ENDS)]
    owner = types.SimpleNamespace(geometry=Geometry(), output=output,
                                  finish_pack=lambda pack: dict(pack, repacked_bytes=1))
    alternate = stages.arena_alternate(field, ENDS)
    levels = {i: "full" for i, ends in enumerate(ENDS) if ends}
    packs, models = stages.Run.build_arena(owner, 10, loaded, levels, [0.] * 12, [], '', {}, alternate)
    return owner.geometry.calls, packs, models


class ArenaAlternateTests(unittest.TestCase):
    def setUp(self):
        import tempfile
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.output = Path(self.directory.name)

    def test_pyrite_model_carries_both_clips(self):
        calls, packs, models = build(self.output, PYRITE)
        model0 = [c for c in calls if c[0] == ["m0a", "m0b"]]
        self.assertEqual(len(model0), 1)
        _, schedules, fps, cameras = model0[0]
        # Pack clip 0 is the default (source clip 1), pack clip 1 the alternate.
        self.assertEqual([(clip, loop) for clip, _, loop in schedules], [(1, True), (0, True)])
        long_frames, short_frames = schedules[0][1], schedules[1][1]
        self.assertEqual((long_frames[0], long_frames[-1]), (0., 300.))
        self.assertEqual((short_frames[0], short_frames[-1]), (0., 4.))
        # One rate for both: the short clip's steps match the long clip's.
        step = 60. / fps
        self.assertAlmostEqual(long_frames[1] - long_frames[0], step, places=6)
        self.assertLessEqual(abs((short_frames[1] - short_frames[0]) - step), step)
        self.assertEqual(cameras, len(long_frames) + len(short_frames))
        self.assertNotIn("m0a", calls[0][0])  # nothing of model 0 in the static pool
        self.assertEqual([p.get("alternate_clip") for p in packs if p["sampling"] == "alternate"], [1])
        self.assertTrue(all(p.get("alternate_clip") is None for p in packs if p["sampling"] != "alternate"))
        self.assertEqual([m["level"] for m in models if m["model"] == 0], ["alternate"])

    def test_descriptor_names_the_alternate(self):
        stage = stages.encode_stage([0.] * 12, [("a.c3t", None), ("b.c3t", 1), "c.c3t"])
        words = [struct.unpack_from("<5I", stage, 128 + 128 * i + 48) for i in range(3)]
        self.assertEqual([w[2] for w in words], [0, 0, 0])            # +56: the clip
        self.assertEqual([w[4] for w in words], [0xFFFFFFFF, 1, 0xFFFFFFFF])  # +64: the alternate
        self.assertEqual(stages.encode_stage([0.] * 12, ["c.c3t"]),
                         stages.encode_stage([0.] * 12, [("c.c3t", None)]))
        with self.assertRaisesRegex(ValueError, "alternate"):
            stages.encode_stage([0.] * 12, [("b.c3t", 0)])

    def test_other_floors_are_unchanged(self):
        self.assertEqual(stages.arena_alternate(0xDE, ENDS), {})
        calls, packs, _ = build(self.output, 0xDE)
        self.assertNotIn("alternate", [p["sampling"] for p in packs])
        self.assertTrue(all(clip == 0 for _, schedule, _, _ in calls for clip, _, _ in schedule))

    def test_missing_clip_is_an_error(self):
        with self.assertRaisesRegex(ValueError, "no model 0 clips"):
            stages.arena_alternate(PYRITE, [[4.]] + ENDS[1:])


if __name__ == "__main__":
    unittest.main()
