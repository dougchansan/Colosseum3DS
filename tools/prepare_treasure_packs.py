#!/usr/bin/env python3
"""Prepare the treasure models of profile floors (defect 98).

floor.c _floorInitTresure opens every row of the common treasure table
(tools/prepare_story.py extract_treasure) as a person: kind 1 is the chest
(field_common resource 0x03770400), kind 2 the item (0x03780400). Each floor
that has rows of a kind gets one pack of that model, lit and framed with the
floor's own camera and lights as the heal machine's Poke Balls are:
<prefix>_treasure<kind>.c3t (src/field_story.c c3_field_treasure_file). Every
source clip is kept at its own index, one-shot; the runtime chooses the clip.

Kind 3 (0x03790400, five rows) is not prepared: its animation has a channel
the converter does not admit, so those rows stay undrawn.

Outputs contain original game data and belong in a private directory.
"""
import argparse
import json
from pathlib import Path
import tempfile

import prepare_title as title
from prepare_boot_media import verify_disc
from prepare_model import check_output
from prepare_outskirt import PROFILES as COMMON_PROFILES, admit_archive, member
from prepare_floor import FLOORS, admit_floor, common_rel
from prepare_story import extract_treasure

TREASURE_MODELS = {1: 0x03770400, 2: 0x03780400}


def treasure_file(prefix, kind):
    """<prefix>_treasure<kind>.c3t, as src/field_story.c c3_field_treasure_file names it."""
    if kind not in TREASURE_MODELS:
        raise ValueError("No prepared treasure model for kind %r" % kind)
    return "%s_treasure%d.c3t" % (prefix, kind)


def treasure_kinds(rows, floor):
    """The drawn kinds (1 chest, 2 item) among a floor's treasure rows."""
    return sorted({(row["flags"] >> 5) & 7 for row in rows if row["floor"] == floor} & set(TREASURE_MODELS))


def prepare_floor_treasure(archive, field_common, profile, kinds, output, approximate=False):
    from prepare_field_geometry import load_scene, Model, build_mesh, prepare_pack_set, fixed_lights, sample_sequence
    import prepare_field_geometry as geometry
    # Surveyed floors (tools/prepare_tour.py) take their recorded fallbacks,
    # such as the first values of an animated light.
    approximate = bool(profile.get("auto")) or approximate
    geometry.APPROXIMATE["enabled"] = approximate
    geometry.APPROXIMATIONS.clear()
    title.APPROXIMATE_HOOK = geometry.approximate if approximate else None
    data, raw, scene = load_scene(archive, profile["map"])
    if not scene.cameras:
        raise ValueError("Original floor scene has no camera")
    camera = scene.cameras[0]
    fixed = (*camera.position, *camera.target_position, camera.roll, camera.field_of_view,
             camera.near, camera.far, camera.aspect, 0.)
    lights = fixed_lights(raw, data)
    version = profile.get("pack_format", 2)
    reports = []
    for kind in kinds:
        resource = TREASURE_MODELS[kind]
        _data, model_raw, model_scene = load_scene(field_common, resource)
        if len(model_scene.models) != 1:
            raise ValueError("A treasure resource must hold one model")
        model = Model(model_scene.models[0], model_raw.models[0])
        meshes = [build_mesh(model, i) for i in range(len(model.meshes))]
        schedules = [(clip, sample_sequence(end) if end else [0.], False) for clip, end in enumerate(model.ends or [0.])]
        samples = sum(len(sequence) for _, sequence, _ in schedules)
        stem = treasure_file(profile["prefix"], kind)[:-len(".c3t")]
        group = prepare_pack_set(meshes, schedules, 60, [fixed] * samples, lights,
                                 COMMON_PROFILES["field_common.fsys"][1], output, stem,
                                 expected_count=1, format_version=version, gpu_textures=True)
        group[0].update(source_resource="%08x" % resource, sampling="treasure", treasure_kind=kind,
                        source_clip_ends=list(model.ends))
        reports += group
    return reports


def prepare(disc, output, parser, floors=None, approximate_all=False):
    from prepare_field_geometry import import_parser
    disc, output = verify_disc(disc), check_output(output)
    if output.exists():
        raise ValueError("Choose a new private output directory")
    import_parser(title.verify_parser(parser))
    common = admit_archive(disc / "files" / "common.fsys")
    field_common = admit_archive(disc / "files" / "field_common.fsys")
    rows = extract_treasure(member(common, common_rel(common)), set(range(0x10000)))
    output.parent.mkdir(parents=True, exist_ok=True)
    results, failures = [], []
    with tempfile.TemporaryDirectory(prefix=".treasure-", dir=output.parent) as temporary:
        stage = Path(temporary) / "stage"
        stage.mkdir()
        for name in sorted(FLOORS):
            profile = FLOORS[name]
            if floors and name not in floors:
                continue
            kinds = treasure_kinds(rows, profile["floor"])
            if not kinds:
                continue
            # A floor that stops (an unreviewed light, say) is reported and
            # skipped, as tools/prepare_tour.py does; its treasure stays undrawn.
            try:
                archive = admit_floor(disc, profile)
                reports = prepare_floor_treasure(archive, field_common, profile, kinds, stage, approximate_all)
            except (OSError, ValueError, KeyError, IndexError, ZeroDivisionError) as error:
                failures.append({"floor_profile": name, "floor": profile["floor"], "reason": str(error)})
                continue
            results.append({"floor_profile": name, "floor": profile["floor"], "kinds": kinds,
                            "packs": [{k: report[k] for k in ("file", "bytes", "sha256") if k in report}
                                      for report in reports]})
        stage.rename(output)
    return {"floors": results, "failures": failures}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--disc", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--floor", action="append", choices=sorted(FLOORS),
                        help="only this profile floor (repeatable); default every floor with treasure")
    parser.add_argument("--approximate-all", action="store_true",
                        help="take recorded approximations on reviewed floors too")
    parser.add_argument("--parser", type=Path, default=title.ROOT / "vendor/hsd-importer")
    args = parser.parse_args()
    try:
        results = prepare(args.disc, args.output, args.parser, set(args.floor or ()), args.approximate_all)
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, "Treasure preparation failed: %s\n" % error)
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
