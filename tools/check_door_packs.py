#!/usr/bin/env python3
"""Fail when a floor with door rows has no door table on an SD boot tree.

On the console a floor whose original door table (common REL125, floor_event.c
FloorDoorEntry; area-doors.json) has rows but whose <prefix>.c3d is missing
keeps every door's collision on: native 60 logs door_table_not_bound and the
doors are walls (2026-11-26, Agate and Mt. Battle). The same holds for a
door model a .c3d names but the card lacks (the door opens with no model) and
for a treasure table (<prefix>.c3r) whose floor has treasure rows.

A boot tree is also checked for stale tables: a .c3d or .c3r whose bytes differ
from the one built (door-packs.json sha256). An older table can lack the model
names a newer build carries; then its doors open in collision only and their
models stay drawn shut (defect 78: the Lab main gate, cipher-lane f041.c3d).
A listing has no contents, so it is checked for presence only.

Inputs are the output directory of
  prepare_story.py --doors-only [--surveyed] [--door-models <tour boot>]
(area-doors.json and door-packs.json) and the boot tree to check: a local
copy of sdmc:/3ds/Colosseum3DS/boot (files directly in it or grouped under
packs/<group>/, tools/sd_pack_layout.py) or a text listing of its file names
(one per line; paths and "a -> b" plan lines are reduced to the names).

  tools/check_door_packs.py --doors <doors-only output> --boot <boot dir>
  tools/check_door_packs.py --doors <doors-only output> --listing <sd listing>

Exit status 1 lists every missing file by floor.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

MANIFEST = "door-packs.json"


def listing_names(text):
    """File names in a listing: one per line, last path element of each word."""
    names = set()
    for line in text.splitlines():
        for word in re.split(r"\s+|->", line):
            word = word.strip().rstrip("/")
            if word:
                names.add(word.rsplit("/", 1)[-1])
    return names


def tree_files(boot):
    """{file name: path} of a boot tree (files directly in it or grouped)."""
    return {path.name: path for path in Path(boot).rglob("*") if path.is_file()}


def tree_names(boot):
    return set(tree_files(boot))


def stale_files(manifest, files):
    """{floor: [names]} of tables on the card whose SHA256 differs from the
    built one; rows without a recorded sha256 are not compared."""
    out = {}
    for name, row in sorted(manifest.items()):
        path = files.get(name)
        if path is None or "sha256" not in row:
            continue
        if hashlib.sha256(path.read_bytes()).hexdigest() != row["sha256"]:
            out.setdefault(row["floor"], []).append(name)
    return out


def missing_files(doors, manifest, present):
    """{floor: [missing file names]} for the door rows and door-packs.json
    against the names present on the card. A floor with door rows but no
    door table in the manifest is reported as "<no door table built>"."""
    tables = {row["floor"]: name for name, row in manifest.items() if name.endswith(".c3d")}
    out = {}
    for floor in sorted({row["floor"] for row in doors}):
        if floor not in tables:
            out.setdefault(floor, []).append("<no door table built>")
    for name, row in sorted(manifest.items()):
        for file in [name, *row.get("models", ())]:
            if file not in present:
                out.setdefault(row["floor"], []).append(file)
    return out


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--doors", type=Path, required=True,
                        help="prepare_story.py --doors-only output (area-doors.json, door-packs.json)")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--boot", type=Path, help="local boot tree to check")
    source.add_argument("--listing", type=Path, help="text listing of the card's boot files")
    args = parser.parse_args(argv)
    try:
        doors = json.loads((args.doors / "area-doors.json").read_text(encoding="utf-8"))
        manifest = json.loads((args.doors / MANIFEST).read_text(encoding="utf-8"))
        files = tree_files(args.boot) if args.boot else None
        present = set(files) if files is not None else listing_names(args.listing.read_text(encoding="utf-8"))
        stale = stale_files(manifest, files) if files is not None else {}
    except (OSError, ValueError) as error:
        parser.error(str(error))
    missing = missing_files(doors, manifest, present)
    tables = sum(name.endswith(".c3d") for name in manifest)
    for floor, files in sorted(missing.items()):
        print("floor %03x: missing %s" % (floor, " ".join(files)))
    for floor, files in sorted(stale.items()):
        print("floor %03x: stale %s" % (floor, " ".join(files)))
    print("%d door tables, %d treasure tables, %d door models checked; %d floors incomplete, %d stale" % (
        tables, len(manifest) - tables, sum(len(row.get("models", ())) for row in manifest.values()),
        len(missing), len(stale)))
    return 1 if missing or stale else 0


if __name__ == "__main__":
    sys.exit(main())
