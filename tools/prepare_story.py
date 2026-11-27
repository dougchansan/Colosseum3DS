#!/usr/bin/env python3
"""Extract original field GSVM and message banks for the native port.

No rewritten event script, dialogue, or victory state is generated. These
private packs retain the original instruction and message bytes. The portable
executor yields game-native functions to the scene, which must implement each
one before the original script can continue.

Without --floor this prepares Outskirt Stand's two floors exactly as before.
--floor NAME (repeatable) prepares the named floor_profiles.py rows instead.
--doors-only writes just area-doors.json: the common door/elevator records of
the named floors (floor_event.c FloorDoorEntry), plus one C3D1 door pack
(<floor prefix>.c3d) per floor that has door rows, for native 60, and one
C3R1 treasure pack (<floor prefix>.c3r) per floor that has treasure rows.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from floor_profiles import story_floors
from prepare_boot_media import verify_disc
from prepare_model import check_output
from prepare_outskirt import PROFILES as ARCHIVE_PROFILES, extent, member, rel_data, u32

SOURCE_COMMIT = "51bfe4314a218dfaf9592fc80723c50498d0ee55"
COMMON_REL = "common_rel.rel"
COMMON_REL_PROFILE = (1369520, "0c89e679305f5e84eff3c774b542120c727ff350a0841cfc516235b3556df69e")
# Message banks a floor's natives show from another archive. Relic Forest
# (0x27): native C2's purification runs reliveCeremonyAll on floor 0x385
# (M3_shrine_1F_rl.fsys), whose bank holds messages 3B0B-3B0D, 3B10, 44CE.
FOREIGN_MESSAGES = {
    0x27: (("M3_shrine_1F_rl.fsys", 0x0DAE0A00,
            (707552, "23c4d004e9022f26e40d76c90151aa57c26b6d4c4ac64c00d8e008ab84e2f921")),),
}
# The floors prepared when no --floor is given (the original first area).
DEFAULT_FLOORS = ("outskirt", "shop")


def source_profiles(names):
    """Exact (bytes, SHA256) of every original file the named floors need."""
    floors = story_floors()
    profiles = {floors[name]["archive"]: (floors[name]["bytes"], floors[name]["sha256"])
                for name in names}
    profiles[COMMON_REL] = COMMON_REL_PROFILE
    for name in names:
        for archive, _ident, profile in FOREIGN_MESSAGES.get(floors[name]["floor"], ()):
            profiles[archive] = profile
    return profiles


def area_table(names):
    """floor -> (archive, script member, message member, C3S file name)."""
    floors = story_floors()
    return {floors[name]["floor"]: (floors[name]["archive"], floors[name]["script"],
                                    floors[name]["messages"], floors[name]["story_pack"])
            for name in names}


def extra_message_table(names):
    """floor -> further message members of the same archive (surveyed floors)."""
    floors = story_floors()
    return {floors[name]["floor"]: tuple(floors[name].get("extra_messages", ())) for name in names}


def actor_table(names):
    """floor -> (archive, REL member, module, people offset, people count).

    Published data tables in the pinned GC6E01 revision. These are offsets into
    admitted original files, not replacements for their event/name/lifecycle data.
    """
    floors = story_floors()
    return {floors[name]["floor"]: (floors[name]["archive"], floors[name]["rel"],
                                    floors[name]["module"], floors[name]["people_table"],
                                    floors[name]["people_count"])
            for name in names}


PROFILES = source_profiles(DEFAULT_FLOORS)
AREAS = area_table(DEFAULT_FLOORS)
ACTOR_TABLES = actor_table(DEFAULT_FLOORS)
OPCODE_SIZES = {0: 1, 1: 1, 2: 1, 3: 4, 4: 9, 5: 1, 6: 5, 7: 5, 8: 6,
                0xD: 3, 0xE: 3, 0xF: 2, 0x10: 4, 0x11: 2, 0x12: 2,
                0x13: 2, **{i: 3 for i in range(0x14, 0x20)},
                0x20: 5, 0x21: 3, 0x22: 3, 0x23: 5, 0x24: 5, 0x25: 5}


def be16(data, at):
    if not 0 <= at <= len(data) - 2:
        raise ValueError("Truncated BE16")
    return struct.unpack_from(">H", data, at)[0]


def admit(path, profiles=None):
    size, digest = (PROFILES if profiles is None else profiles)[path.name]
    if path.is_symlink() or path.stat().st_size != size:
        raise ValueError("Unexpected source size/path: " + path.name)
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError("Source differs from admitted GC6E01 revision 0: " + path.name)
    return data


def admit_common_rel(files):
    """The admitted common REL125, loose or as stored in common.fsys.

    A plain disc extraction has no loose common_rel.rel: the module is the
    type-1C member of common.fsys. Either source must give the one admitted
    size and SHA256, so both yield the same bytes or fail.
    """
    files = Path(files)
    loose = files / COMMON_REL
    if loose.is_symlink() or loose.exists():
        return admit(loose, {COMMON_REL: COMMON_REL_PROFILE})
    path = files / "common.fsys"
    size, digest = ARCHIVE_PROFILES["common.fsys"]
    if path.is_symlink() or not path.is_file() or path.stat().st_size != size:
        raise ValueError("Unexpected source size/path: common.fsys")
    archive = path.read_bytes()
    if hashlib.sha256(archive).hexdigest() != digest:
        raise ValueError("Source differs from admitted GC6E01 revision 0: common.fsys")
    table = u32(archive, u32(archive, 24))
    identities = [u32(archive, u32(archive, table + index * 4))
                  for index in range(u32(archive, 12))]
    modules = [data for data in (member(archive, identity) for identity in identities
                                 if (identity >> 8) & 255 == 0x1C)
               if u32(data, 0) == 125]
    if len(modules) != 1:
        raise ValueError("Expected one original common REL125")
    data = modules[0]
    if (len(data) != COMMON_REL_PROFILE[0] or
            hashlib.sha256(data).hexdigest() != COMMON_REL_PROFILE[1]):
        raise ValueError("Source differs from admitted GC6E01 revision 0: " + COMMON_REL)
    return data


def inspect_bank(data, allow_null_entries=False):
    """Walk the original reachable instruction graph without executing natives.

    This is a structural inventory, never a claim that every native function is
    implemented. All function entry points are roots, even later-story ones.
    allow_null_entries admits a function table with zero offsets (a script
    slot the original bank leaves empty); such slots are reported, never run.
    """
    if len(data) < 28 or len(data) > 262144 or data[10]:
        raise ValueError("Invalid original GSVM bank")
    bank, count = be16(data, 0), be16(data, 4)
    if not 0 < count <= 2048 or 24 + 4*count > len(data):
        raise ValueError("Invalid original GSVM function count")
    entries = [u32(data, 24+i*4) for i in range(count)]
    functions = [at for at in entries if at or not allow_null_entries]
    globals_at = u32(data, 16)
    if not functions or min(functions) < globals_at or (min(functions)-globals_at) % 4:
        raise ValueError("Invalid original GSVM globals")
    pending, visited, opcodes = list(functions), {}, set()
    while pending:
        pc = pending.pop()
        if pc in visited:
            continue
        if not min(functions) <= pc < len(data):
            raise ValueError("Original GSVM branch is out of bounds")
        op = data[pc]
        size = OPCODE_SIZES.get(op)
        if size is None or pc + size > len(data):
            raise ValueError(f"Unsupported/truncated opcode {op:02x} at {pc:04x}")
        visited[pc] = size
        opcodes.add(op)
        if op in (6, 7):
            pending.append(u32(data, pc+1))
        if op == 4:
            target = u32(data, pc+1)
            if target >= count or not entries[target]:
                raise ValueError("Invalid original GSVM function call")
            pending.append(entries[target])
        if op not in (1, 5, 6):
            pending.append(pc+size)
    occupied = set()
    for pc, size in visited.items():
        if any(at in occupied for at in range(pc, pc+size)):
            raise ValueError("Original GSVM branches into an operand")
        occupied.update(range(pc, pc+size))
    # Recover the callee constant by walking stack effects backwards within
    # each basic block. This never invents an ID at joins/dynamic producers.
    preceding = {pc+size: pc for pc, size in visited.items()}
    targets = set(functions)
    targets.update(u32(data, pc+1) for pc in visited if data[pc] in (6, 7))

    def native_index(pc, depth):
        for _ in range(128):
            if pc in targets or pc not in preceding:
                return None
            pc = preceding[pc]
            op = data[pc]
            if op in (1, 4, 5, 6, 7):
                return None
            if op == 8:
                if depth == 0:
                    return u32(data, pc+2)
                popped, pushed = 0, 1
            elif op == 2:
                if depth == 0:
                    return 0xffffffff
                popped, pushed = 0, 1
            elif op == 3:
                popped, pushed = be16(data, pc+2), 0
            elif op == 0x10:
                popped, pushed = 1, be16(data, pc+2)
            elif op == 0x20:
                pushed = be16(data, pc+3)
                popped = 1+pushed if data[pc+1] & 0x80 else 2
            elif op in (0x23, 0x24, 0x25):
                if op == 0x25 and depth == 0:
                    return None  # the preceding call wrote its return slot
                popped, pushed = be16(data, pc+3), 0
            elif op in (0xF, 0x11, 0x12, 0x13):
                popped, pushed = 1, 1
            elif op in (0xD, 0xE, 0x21, 0x22) or 0x14 <= op <= 0x1F:
                popped, pushed = 2, 1
            elif op == 0:
                popped, pushed = 0, 0
            else:
                return None
            if depth < pushed:
                return None
            depth += popped-pushed
        return None

    calls = []
    for pc in sorted(visited):
        if data[pc] != 0x25:
            continue
        count = be16(data, pc+3)
        if not 1 <= count <= 9:
            raise ValueError("Original native argument count exceeds runtime limit")
        native = native_index(pc, count-1)
        if native is not None and native >= 0xf7:
            raise ValueError("Original native ID exceeds admitted function table")
        calls.append({"offset": pc, "native": None if native is None else f"{native:02x}",
                      "script_argument_words": count-1})
    return {"id": f"{bank:04x}", "bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
            "globals": (min(functions)-globals_at)//4,
            "functions": [{"index": i, "offset": at} for i, at in enumerate(entries)],
            **({"null_function_entries": [i for i, at in enumerate(entries) if not at]}
               if len(functions) != len(entries) else {}),
            "reachable_instructions": len(visited),
            "opcodes": [f"{op:02x}" for op in sorted(opcodes)],
            "native_calls": calls,
            "required_natives": sorted({c["native"] for c in calls if c["native"] is not None}),
            "unresolved_native_sites": sum(c["native"] is None for c in calls),
            "native_callbacks": "Required callbacks only; implementation is owned and checked by the host scene"}


def encode_pack(floor, banks, messages):
    header = bytearray(64)
    count = len(banks) + len(messages)
    offset = 64 + 16*count
    directory, payload = bytearray(), bytearray()
    for data in banks + messages:
        directory.extend(struct.pack("<4I", be16(data, 0), offset+len(payload), len(data), 0))
        payload.extend(data)
    size = offset + len(payload)
    if size > 1048576:
        raise ValueError("Story pack exceeds runtime allocation limit")
    struct.pack_into("<4s7I", header, 0, b"C3S1", 1, size, floor,
                     len(banks), len(messages), 64, 64+16*len(banks))
    return bytes(header + directory + payload)


def extract_area_metadata(originals, areas=None, actor_tables=None):
    """Retain source event records, floor hooks, and actor name/talk policy.

    floor_character.c dispatches the common event table by kind/floor/source
    ID. floor_bios.c consumes the lifecycle table. char_name_bios.c resolves
    the actor row's name index through the common name/heard-flag table.
    All values and all four event arguments are read from the original data.
    """
    areas = AREAS if areas is None else areas
    actor_tables = ACTOR_TABLES if actor_tables is None else actor_tables
    rel = originals["common_rel.rel"]
    common = rel_data(rel, 125)
    base = u32(rel, u32(rel, 16) + 4*8) & ~3
    event_count, floor_count, name_count = (u32(common, at) for at in
                                          (0x14A704, 0x14A670, 0x14A660))
    if (event_count, floor_count, name_count) != (594, 196, 607):
        raise ValueError("Unexpected original event/floor/name table counts")
    events, lifecycle, names = [], [], []
    event_rows = extent(common, 0x146364, event_count * 28)
    for index in range(event_count):
        kind, _pad, floor, source_id, script, *arguments = struct.unpack_from(
            ">BBH6I", event_rows, index * 28)
        if floor in areas:
            events.append({"index": index, "kind": kind, "floor": floor,
                           "source_id": source_id, "script": hex(script),
                           "args": arguments,
                           "file_offset": hex(base + 0x146364 + index * 28)})
    floor_rows = extent(common, 0x8BCF4, floor_count * 0x4C)
    for index in range(floor_count):
        words = list(struct.unpack_from(">19I", floor_rows, index * 0x4C))
        if words[3] in areas:
            lifecycle.append({"floor": words[3], "resource_group": words[1],
                              "file_offset": hex(base + 0x8BCF4 + index * 0x4C),
                              "index": index, "raw_words": words,
                              **dict(zip(("init_script", "pre_script", "main_script",
                                          "post_script", "pre_native", "main_native",
                                          "post_native"), words[11:18]))})
    if sorted(row["floor"] for row in lifecycle) != sorted(areas):
        raise ValueError("Missing or duplicate original area lifecycle")
    name_rows = extent(common, 0x1A34, name_count * 8)
    for floor, (archive, identity, module, start, count) in actor_tables.items():
        actors = extent(rel_data(member(originals[archive], identity), module),
                        start, count * 36)
        for index in range(count):
            at = index * 36
            name_index = be16(actors, at + 8)
            if name_index >= name_count:
                raise ValueError("Original actor name index is out of bounds")
            policy = actors[at + 1]
            names.append({"floor": floor, "actor": index, "name_index": name_index,
                          "hear_flag": be16(name_rows, name_index * 8),
                          "name_message": u32(name_rows, name_index * 8 + 4),
                          "talk_start": (policy >> 6) & 3,
                          "talk_end": (policy >> 4) & 3})
    return {"area-events.json": events, "area-lifecycle.json": lifecycle,
            "actor-names.json": names}


DOOR_FIELDS = ("open_anim", "close_anim", "open_end_anim", "close_end_anim", "pad04",
               "alternate_anim_a", "alternate_anim_b", "door_type", "part_index", "pad09",
               "collision_id", "floor", "open_flag", "close_flag", "pad12", "resource_id")


def extract_doors(rel, floors):
    """Original door/elevator records (24 bytes) of the given floor numbers.

    common_rel._prolog publishes the table at data+0x8FE24 with its count at
    data+0x14A690. floor_event.c:FloorDoorEntry names the fields; floor.c
    reads the owning floor at +0x0C. The table index is the door number the
    common door scripts and the door/elevator natives receive.
    """
    common = rel_data(rel, 125)
    base = u32(rel, u32(rel, 16) + 4*8) & ~3
    count = u32(common, 0x14A690)
    if not 1 <= count <= 1024:
        raise ValueError("Unexpected original door table count")
    rows = extent(common, 0x8FE24, count * 24)
    doors = []
    for index in range(count):
        values = struct.unpack_from(">4bB2b2BBh3HHI", rows, index * 24)
        row = dict(zip(DOOR_FIELDS, values))
        if row["floor"] in floors:
            doors.append({"index": index, **row, "resource_id": "%08x" % row["resource_id"],
                          "file_offset": hex(base + 0x8FE24 + index * 24)})
    return doors


def door_objects(profile, doors):
    """Door-table row -> object model of the profile's floor (native 60).

    A reviewed row keeps its door_objects. A surveyed row (auto) has none,
    and leaving its door rows unnamed hid every door model while its CCD
    object still blocked the way: Duking's bookshelf (0x14 row 28), which
    surface 6 slides open, stood invisible in front of the 0x15 doorway.
    floor.c _floorLoadMap registers map model n as modelBase | n
    ((map & 0xFFFF0000) | 0x1000 | n) and floor_event.c resolves the door
    row's resourceId through it, so the low 12 bits name the model;
    prepare_floor.py makes each such model an object pack."""
    if "door_objects" in profile or not profile.get("auto") or not profile.get("map"):
        return dict(profile.get("door_objects", {}))
    base = (profile["map"] & 0xFFFF0000) | 0x1000
    return {row["index"]: int(row["resource_id"], 16) & 0xFFF for row in doors
            if row["floor"] == profile["floor"] and int(row["resource_id"], 16) & ~0xFFF == base}


def retained_parts(manifests):
    """Object pack file -> {source part: sampled bone} from prepare_floor.py
    manifests (object packs that keep an elevator part as a bone)."""
    out = {}
    for path in manifests:
        manifest = json.loads(Path(path).read_text(encoding="utf-8"))
        for record in manifest.get("objects", ()):
            parts = {int(part): bone for part, bone in record.get("retained_parts", {}).items()}
            if parts:
                out[record["file"]] = parts
    return out


def elevator_bone(row, file, retained):
    """An elevator row (door type 2) with a named object pack that keeps its
    part (GSmodelGetPart(model, partIndex)) records that sampled bone + 1
    (C3D part_bone_plus_one; src/field_story.c native C5 reads it)."""
    bone = retained.get(file, {}).get(row["part_index"]) if row["door_type"] == 2 and file else None
    return {**row, "part_bone_plus_one": bone + 1} if bone is not None else row


# C3D row index of a map object without a door-table row (src/area.h
# C3_AREA_MAP_OBJECT_ROW | model): after every door row, never a native 60 index.
MAP_OBJECT_ROW = 0x80000000


def map_object_rows(profile):
    """C3D rows of the profile's map_objects: object models no door row names.

    floor.c floorInitMap registers map model n as resource modelBase | n
    (floorReadMakeModelResID: the map member's group, type 0x10) and opens it
    with floorOpenObject, which loops clip 0 at rate 0.5; natives 73-75 then
    play its clips by that resource. The row has no door fields. A floor
    without a map (a menu or cut-scene floor) has none."""
    if not profile.get("map_objects"):
        return []
    base = (profile["map"] & 0xFFFF0000) | 0x1000
    return [{"index": MAP_OBJECT_ROW | model, "floor": profile["floor"], "open_anim": -1, "close_anim": -1,
             "open_end_anim": -1, "close_end_anim": -1, "alternate_anim_a": -1, "alternate_anim_b": -1,
             "door_type": 0, "part_index": 0, "collision_id": -1, "open_flag": 0, "close_flag": 0,
             "resource_id": "%08x" % (base | model)} for model in profile.get("map_objects", ())]


def encode_door_pack(floor, rows, files=None):
    """C3D1, read by c3_area_doors_parse (src/area.c): a 32-byte header and one
    64-byte little-endian row per door of the floor, in table order, then one
    per map object (map_object_rows). files maps a row index to its prepared
    object pack (prepare_floor.py <prefix>_obj<n>); a door row without one
    keeps an empty name, and native 60 then changes only the flags and
    collision, as for a missing model. A map object row always names one."""
    files = files or {}
    rows = sorted(rows, key=lambda row: row["index"])
    if not rows or len(rows) > 16 or any(row["floor"] != floor for row in rows):
        raise ValueError("Door pack rows must belong to one floor and fit its bound")
    body = bytearray()
    for row in rows:
        anims = [row[key] for key in ("open_anim", "close_anim", "open_end_anim", "close_end_anim",
                                      "alternate_anim_a", "alternate_anim_b")]
        if (any(not -1 <= value < 64 for value in anims) or row["collision_id"] < -1 or
                not 0 <= row.get("part_bone_plus_one", 0) <= 64):
            raise ValueError("Door row %d exceeds the runtime pack" % row["index"])
        if row["index"] & MAP_OBJECT_ROW and (
                row["door_type"] or any(value != -1 for value in anims) or row["collision_id"] != -1 or
                row["open_flag"] or row["close_flag"] or not files.get(row["index"]) or
                not int(row["resource_id"], 16)):
            raise ValueError("Map object row %#x carries door fields or no object pack" % row["index"])
        name = files.get(row["index"], "").encode("ascii")
        if len(name) >= 40 or not all(c in b"abcdefghijklmnopqrstuvwxyz0123456789_." for c in name):
            raise ValueError("Door object pack name is not a runtime file name")
        body += struct.pack("<I6b2BhHHHI40s", row["index"], *anims, row["door_type"], row["part_index"],
                            row["collision_id"], row["open_flag"], row["close_flag"], row.get("part_bone_plus_one", 0),
                            int(row["resource_id"], 16), name)
    header = struct.pack("<4s5I8x", b"C3D1", 1, 32 + len(body), floor, len(rows), 64)
    return header + bytes(body)


def extract_treasure(rel, floors):
    """Original treasure rows (28 bytes) of the given floor numbers.

    common_rel._prolog publishes lbl_80478EBC = data+0x11BFAC with its count
    at data+0x14A6D0 (floor_event.c FloorTreasureEntry, floor.c
    _floorInitTresure): flags (bits 2-4 the gift type of floorEventGetTresure,
    bits 5-7 the kind: 1 chest, 2 and 3 items), count, rotation in degrees,
    floor, the flag that records it taken, the flag that must be set for it
    to show (high half of +8), the item (money for type 2) and x, y, z. The
    table index is the one native CB (floorEventChangeTresure) receives.
    """
    common = rel_data(rel, 125)
    count = u32(common, 0x14A6D0)
    if not 1 <= count <= 512:
        raise ValueError("Unexpected original treasure table count")
    rows = extent(common, 0x11BFAC, count * 28)
    out = []
    for index in range(count):
        flags, number, rotation, floor, taken, hide, low, item, x, y, z = struct.unpack_from(">BBhHHHHIfff", rows, index * 28)
        if floor in floors:
            out.append({"index": index, "floor": floor, "flags": flags, "count": number, "rotation": rotation,
                        "taken_flag": taken, "hide_flag": hide, "word8_low": low, "item": item,
                        "position": [x, y, z]})
    return out


def encode_treasure_pack(floor, rows):
    """C3R1, read by c3_field_story_load_treasure (src/field_story.c): a
    16-byte header and one 32-byte little-endian row per treasure of the
    floor, in table order (the order floor.c numbers its 0x7FFF people)."""
    rows = sorted(rows, key=lambda row: row["index"])
    if not rows or len(rows) > 32 or any(row["floor"] != floor for row in rows):
        raise ValueError("Treasure pack rows must belong to one floor and fit its bound")
    body = bytearray()
    for row in rows:
        body += struct.pack("<HBBHhHHI3fI", row["index"], row["flags"], row["count"], row["floor"], row["rotation"],
                            row["taken_flag"], row["hide_flag"], row["item"], *row["position"], 0)
    return struct.pack("<4s3I", b"C3R1", 1, floor, len(rows)) + bytes(body)


DOOR_MANIFEST = "door-packs.json"


def door_model_names(pack):
    """Object pack file names a C3D1 pack's rows name, in row order."""
    count = struct.unpack_from("<I", pack, 16)[0]
    names = (pack[32 + 64*i + 24:32 + 64*i + 64].rstrip(b"\0").decode("ascii") for i in range(count))
    return [name for name in names if name]


def write_door_packs(output, names, doors, treasure, retained, model_dirs=()):
    """Write each named floor's C3D1 door pack and C3R1 treasure pack, copy
    the object packs the door packs name from model_dirs (prepare_tour.py or
    prepare_floor.py output) when given, and write door-packs.json: pack ->
    floor, rows, sha256 and its door models. A door pack whose models are in
    none of model_dirs stops the build: on the console such a door would open
    its collision with no model (tools/check_door_packs.py)."""
    floors = story_floors()
    packs, missing = {}, []
    for name in names:
        profile = floors[name]
        floor, prefix = profile["floor"], profile["story_pack"][:-len(".c3s")]
        own = [row for row in doors if row["floor"] == floor] + map_object_rows(profile)
        if own:
            objects = {**door_objects(profile, doors),
                       **{MAP_OBJECT_ROW | model: model for model in profile.get("map_objects", ())}}
            files = {row: "%s_obj%d.c3t" % (prefix, model) for row, model in objects.items()}
            own = [elevator_bone(row, files.get(row["index"]), retained) for row in own]
            pack = encode_door_pack(floor, own, files)
            (output / (prefix + ".c3d")).write_bytes(pack)
            models = door_model_names(pack)
            packs[prefix + ".c3d"] = {"floor": floor, "rows": len(own),
                                      "sha256": hashlib.sha256(pack).hexdigest(), "models": models}
            if model_dirs:
                for model in models:
                    source = next((Path(d) / model for d in model_dirs if (Path(d) / model).is_file()), None)
                    if source is None:
                        missing.append(model)
                    elif source.resolve() != (output / model).resolve():
                        (output / model).write_bytes(source.read_bytes())
        found = [row for row in treasure if row["floor"] == floor]
        if found:
            pack = encode_treasure_pack(floor, found)
            (output / (prefix + ".c3r")).write_bytes(pack)
            packs[prefix + ".c3r"] = {"floor": floor, "rows": len(found),
                                      "sha256": hashlib.sha256(pack).hexdigest()}
    (output / DOOR_MANIFEST).write_text(json.dumps(packs, indent=1, sort_keys=True) + "\n", encoding="utf-8")
    if missing:
        raise ValueError("Door models not found in --door-models: " + " ".join(sorted(missing)))
    return packs


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--disc", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--floor", action="append", choices=sorted(story_floors()),
                        help="Floor profile to prepare (repeatable; default: outskirt and shop)")
    parser.add_argument("--doors-only", action="store_true",
                        help="Write only area-doors.json for the selected floors")
    parser.add_argument("--surveyed", action="store_true",
                        help="Also select every surveyed floor (C3_FLOOR_SURVEY auto profiles)")
    parser.add_argument("--door-models", action="append", type=Path, default=[],
                        help="--doors-only: directory holding the <prefix>_obj<n>.c3t door models to copy "
                             "(prepare_tour.py output; repeatable, first match wins)")
    parser.add_argument("--floor-manifest", action="append", type=Path, default=[],
                        help="prepare_floor.py manifest whose object packs retain elevator parts (repeatable)")
    args = parser.parse_args()
    try:
        surveyed = [name for name, row in sorted(story_floors().items()) if row.get("auto")] if args.surveyed else []
        if args.surveyed and not surveyed:
            raise ValueError("--surveyed needs C3_FLOOR_SURVEY")
        names = tuple(dict.fromkeys([*(args.floor or ()), *surveyed] or DEFAULT_FLOORS))
        profiles, areas, actor_tables = source_profiles(names), area_table(names), actor_table(names)
        extra_messages = extra_message_table(names)
        disc, output = verify_disc(args.disc), check_output(args.output)
        if args.doors_only:
            common_rel = admit_common_rel(disc / "files")
            doors = extract_doors(common_rel, set(areas))
            treasure = extract_treasure(common_rel, set(areas))
            encoded = (json.dumps(doors, indent=2)+"\n").encode("utf-8")
            output.mkdir(parents=True, exist_ok=True)
            (output / "area-doors.json").write_bytes(encoded)
            packs = write_door_packs(output, names, doors, treasure,
                                     retained_parts(args.floor_manifest), args.door_models)
            print(json.dumps({"output": str(output), "file": "area-doors.json", "records": len(doors),
                              "bytes": len(encoded), "sha256": hashlib.sha256(encoded).hexdigest(),
                              "door_packs": packs}, indent=2))
            return
        originals = {name: (admit_common_rel(disc / "files") if name == COMMON_REL
                            else admit(disc / "files" / name, profiles)) for name in profiles}
        output.mkdir(parents=True, exist_ok=True)
        area_metadata = extract_area_metadata(originals, areas, actor_tables)
        rel = originals["common_rel.rel"]
        # REL125 data+0x89CFC is common GSVM bank0596. It ends at the next
        # published table data+0x8BCB4. The admitted binary keeps this precise.
        base = u32(rel, u32(rel, 16) + 4*8) & ~3
        common = rel[base+0x89CFC:base+0x8BCB4]
        # Common English message group (684 entries). Its last GSchar string
        # ends at +0x124DD; alignment bytes and following groups are excluded.
        # Native TV news B6 uses message 0x426E from this original group.
        common_messages = rel[base+0x647B4:base+0x647B4+0x124DD]
        # Original common names/system strings, including charName index1's
        # message1014 and the unknown-speaker glyph message0FA3.
        common_names = rel[base+0x58044:base+0x647B4]
        common_info = inspect_bank(common)
        if (be16(common, 0) != 0x596 or be16(common_messages, 4) != 684
                or be16(common_names, 4) != 2018):
            raise ValueError("Unexpected original common script bank")
        report = {"source_commit": SOURCE_COMMIT, "format": "C3S1", "areas": [],
                  "original_files": {name: {"bytes": p[0], "sha256": p[1]} for name, p in profiles.items()},
                  "common_bank": common_info, "metadata_files": [],
                  "common_messages": {"data_offset": "647b4", "bytes": len(common_messages),
                                      "count": be16(common_messages, 4),
                                      "sha256": hashlib.sha256(common_messages).hexdigest()},
                  "common_names": {"data_offset": "58044", "bytes": len(common_names),
                                   "count": be16(common_names, 4),
                                   "sha256": hashlib.sha256(common_names).hexdigest()},
                  "scope": "Original banks/data only. Native engine services are separately ported and checked."}
        for floor, (filename, script_id, message_id, outname) in areas.items():
            bank = member(originals[filename], script_id)
            # A floor without its own message bank (Snagem Hideout 0x88).
            messages = member(originals[filename], message_id) if message_id is not None else None
            info = inspect_bank(bank, allow_null_entries=True)
            if be16(bank, 0) != 0x100:
                raise ValueError("Unexpected original field script bank")
            extra = [member(originals[filename], ident) for ident in extra_messages.get(floor, ())]
            extra += [member(originals[archive], ident) for archive, ident, _p in FOREIGN_MESSAGES.get(floor, ())]
            own = [messages] if messages is not None else []
            packed = encode_pack(floor, [bank, common], [*own, *extra, common_messages, common_names])
            (output / outname).write_bytes(packed)
            report["areas"].append({"floor": floor, "file": outname, "bytes": len(packed),
                "sha256": hashlib.sha256(packed).hexdigest(), "bank": info,
                "script_member": f"{script_id:08x}",
                "message_member": f"{message_id:08x}" if messages is not None else None,
                "message_sha256": hashlib.sha256(messages).hexdigest() if messages is not None else None,
                "message_count": be16(messages, 4) if messages is not None else 0})
        for filename, records in area_metadata.items():
            encoded = (json.dumps(records, indent=2)+"\n").encode("utf-8")
            (output / filename).write_bytes(encoded)
            report["metadata_files"].append({"file": filename, "records": len(records),
                                             "bytes": len(encoded),
                                             "sha256": hashlib.sha256(encoded).hexdigest()})
        report["metadata_sources"] = {
            "common_rel_data": {
                "events": {"offset": "146364", "count_offset": "14a704", "stride": 28},
                "lifecycle": {"offset": "8bcf4", "count_offset": "14a670", "stride": 76},
                "names": {"offset": "1a34", "count_offset": "14a660", "stride": 8}},
            "actors": [{"floor": floor, "archive": a[0], "member": f"{a[1]:08x}",
                        "module": a[2], "data_offset": f"{a[3]:x}",
                        "count": a[4], "stride": 36} for floor, a in actor_tables.items()]}
        (output / "story-manifest.json").write_text(json.dumps(report, indent=2)+"\n")
        print(json.dumps({"output": str(output),
                          "packs": [{k: a[k] for k in ("file", "bytes", "sha256")}
                                    for a in report["areas"]],
                          "metadata_files": report["metadata_files"]}, indent=2))
    except (OSError, ValueError, struct.error) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
