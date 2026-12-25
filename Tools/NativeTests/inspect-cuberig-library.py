"""Independent source audit for the current, binary Mixamo FBX library.

Run with normal Python, pointing --fbx-addon at Blender's installed
io_scene_fbx if it cannot be discovered beside blender.exe. No scene,
renderer, import operator or game process is started. Read raw connected FBX
curves rather than trusting the baker's 'mapped' or 'duration' fields.
"""
import argparse
import collections
import hashlib
import importlib
import json
import math
from pathlib import Path
import shutil
import sys
import types
import zipfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "Res/Model/AnimationAssetLibrary"
CATALOG = ROOT / "Res/Gameplay/CubeRig/Library"
DIGITS = {f"{s}Hand{d}{i}" for s in ("Left", "Right")
          for d in ("Thumb", "Index", "Middle", "Ring", "Pinky") for i in range(1, 5)}
DETAIL = DIGITS | {"Spine1", "HeadTop_End", "LeftToe_End", "RightToe_End"}


def check(value, message):
    if not value:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def fbx_reader(override):
    candidates = [override] if override else []
    if not candidates:
        exe = shutil.which("blender")
        for home in ([Path(exe).parent] if exe else []) + [Path("D:/Blender Foundation")]:
            candidates.extend(sorted(home.glob("*/scripts/addons_core/io_scene_fbx"), reverse=True))
    for path in candidates:
        if (path / "parse_fbx.py").is_file():
            # Blender distributes this raw parser for standalone fbx2json as
            # well. Load it without its add-on UI/__init__ (no bpy required).
            pkg = types.ModuleType("_cuberig_fbx_reader")
            pkg.__path__ = [str(path)]
            sys.modules[pkg.__name__] = pkg
            mod = importlib.import_module(pkg.__name__ + ".parse_fbx")
            importlib.import_module(pkg.__name__ + ".fbx_utils_threading")._MULTITHREADING_ENABLED = False
            return mod.parse
    raise ValueError("Blender raw FBX parser not found; pass --fbx-addon <io_scene_fbx folder>")


def child(e, name):
    return next(c for c in e.elems if c.id == name)


def raw_source(parse, path):
    tree, version = parse(path)
    objs = child(tree, b"Objects").elems
    bones = {o.props[0]: o.props[1].split(b"\x00")[0].decode().split(":")[-1]
             for o in objs if o.id == b"Model" and o.props[-1] == b"LimbNode"}
    check(len(set(bones.values())) == len(bones) and bones, f"{path}: invalid/ambiguous skeleton")
    curves = {o.props[0]: o for o in objs if o.id == b"AnimationCurve"}
    nodes = {o.props[0] for o in objs if o.id == b"AnimationCurveNode"}
    check(sum(o.id == b"AnimationStack" for o in objs) == 1 and
          sum(o.id == b"AnimationLayer" for o in objs) == 1, f"{path}: multi-take/layer requires review")
    edges = [c.props for c in child(tree, b"Connections").elems]
    parents = {bones[x]:bones[y] for typ, x, y, *_ in edges if typ == b"OO" and x in bones and y in bones}
    check(len(parents) == len(bones) - 1 and "Hips" not in parents, f"{path}: unexpected root/multiple parents")
    props = {x:(bones[y], prop.decode()) for typ, x, y, *p in edges if typ == b"OP" and x in nodes and y in bones
             for prop in p}
    lo, hi = math.inf, -math.inf
    varying = set()
    for typ, x, y, *_ in edges:
        if typ != b"OP" or x not in curves or y not in props:
            continue
        name, prop = props[y]
        obj = curves[x]
        times = child(obj, b"KeyTime").props[0]
        vals = child(obj, b"KeyValueFloat").props[0]
        check(len(times) == len(vals) and len(times), f"{path}: invalid curve {name}")
        lo, hi = min(lo, times[0]), max(hi, times[-1])
        # Raw Euler range is an indicator of authored variation only; not an
        # angular error measure (Euler channels may wrap).
        if max(vals) - min(vals) > (.05 if prop == "Lcl Rotation" else .0001):
            varying.add((name, prop))
    tick = 141120000 if version >= 8000 else 46186158000
    for flags in child(tree, b"FBXHeaderExtension").elems:
        if flags.id == b"OtherFlags":
            for attr in flags.elems:
                if attr.id == b"TCDefinition":
                    check(attr.props[0] in (0, 127), f"{path}: unknown FBX clock")
                    tick = {0:141120000, 127:46186158000}[attr.props[0]]
    check(math.isfinite(hi-lo) and hi > lo, f"{path}: no timed channels")
    return set(bones.values()), parents, varying, (hi - lo) / tick


def discover():
    files = {p.relative_to(SOURCE).as_posix():p for p in SOURCE.rglob("*") if p.suffix.lower() == ".fbx"}
    hashes = {k:digest(p.read_bytes()) for k, p in files.items()}
    seen = {}
    for path in sorted(SOURCE.rglob("*.zip")):
        with zipfile.ZipFile(path) as archive:
            for member in archive.infolist():
                if not member.filename.lower().endswith(".fbx"):
                    continue
                relative = (path.relative_to(SOURCE).with_suffix("") / member.filename).as_posix()
                check(relative not in seen and relative in files, f"{path}: unpaired/duplicate {member.filename}")
                seen[relative] = digest(archive.read(member))
                check(seen[relative] == hashes[relative], f"{relative}: archive/loose data conflict")
    check(files, "empty animation library")
    return files, hashes, len(seen)


def load_index():
    entries = json.loads((CATALOG / "source_index.json").read_text(encoding="utf8"))["sources"]
    indexed = {row["source"]:row for row in entries}
    check(len(indexed) == len(entries) == len({r["clip"] for r in entries}), "duplicate catalog identity")
    manifest = (CATALOG / "animation_manifest.cuberigmanifest").read_text(encoding="utf8").splitlines()
    check(manifest[0] == "CUBERIG_MANIFEST 1" and manifest[-1] == "endmanifest", "bad catalog manifest")
    rows = {}
    for line in manifest[1:-1]:
        f = line.split()
        check(f[::2] == ["clip", "path", "set", "looping", "duration", "rootMotionDistance"]
              and f[1] not in rows, f"bad catalog entry {line}")
        rows[f[1]] = f
    check(set(rows) == {r["clip"] for r in entries}, "manifest/index membership differs")
    return indexed, rows


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--source-only", action="store_true")
    ap.add_argument("--fbx-addon", type=Path)
    ap.add_argument("--report", type=Path)
    ap.add_argument("--oracle", type=Path, help="Also verify each independently exported reference belongs to this exact FBX")
    args = ap.parse_args()
    parse = fbx_reader(args.fbx_addon)
    files, hashes, mirrors = discover()
    spec = json.loads((CATALOG.parent / "cube_rig_v1_spec.json").read_text(encoding="utf8"))
    core = {row["sourceBone"] for row in spec["nodes"] if row["sourceBone"]}
    indexed, rows = ({}, {}) if args.source_only else load_index()
    if indexed:
        check(set(indexed) == {p.relative_to(ROOT).as_posix() for p in files.values()}, "missing/extra source identity")
    counts = collections.Counter()
    changed = collections.Counter()
    hierarchy = None
    shortest, longest = math.inf, 0.
    for rel, path in sorted(files.items()):
        try:
            bones, parents, varying, duration = raw_source(parse, path)
            if hierarchy is None:
                hierarchy = parents
            check(hierarchy == parents, f"{rel}: unexpected alternate hierarchy")
            check(bones == core | DETAIL and core.isdisjoint(DETAIL), f"{rel}: unmapped/absent source joints {bones ^ (core | DETAIL)}")
            rotations = {b for b, prop in varying if prop == "Lcl Rotation"}
            translations = {b for b, prop in varying if prop == "Lcl Translation"}
            scales = {b for b, prop in varying if prop == "Lcl Scaling"}
            check(not scales and translations <= {"Hips"}, f"{rel}: bone scale/non-root translation needs retarget policy")
            changed.update(rotations)
            for label, names in (("withFingerVariation", DIGITS), ("withSpine1Variation", {"Spine1"}),
                                 ("withToeRotationVariation", {"LeftToeBase", "RightToeBase"})):
                counts[label] += bool(names & rotations)
            shortest, longest = min(duration, shortest), max(duration, longest)
            if args.oracle:
                with (args.oracle / Path(rel).with_suffix(".ref")).open(encoding="ascii") as oracle:
                    check(oracle.readline().strip() == "sha256 " + hashes[rel], f"{rel}: stale source oracle")
            if not args.source_only:
                src = path.relative_to(ROOT).as_posix()
                row = indexed[src]
                check(row["sourceSha256"].lower() == hashes[rel], f"{src}: stale source")
                f = rows[row["clip"]]
                check(row["group"] == f[5] and bool(int(f[7])) == row["looping"] and
                      abs(float(f[11]) - row["rootMotionDistance"]) < .00001, f"{rel}: inconsistent motion/loop metadata")
                clip = (ROOT / f[3]).resolve()
                check(clip.is_relative_to(CATALOG.resolve()) and clip.suffix == ".cuberigclip", f"{rel}: unsafe path")
                check(abs(float(f[9]) - duration) < .001, f"{rel}: baked duration {f[9]} vs raw FBX {duration}")
                check(digest(clip.read_bytes()) == row["outputSha256"].lower(), f"{rel}: stale clip")
                check(digest(clip.with_suffix(".cubedetail").read_bytes()) == row["detailSha256"].lower(), f"{rel}: stale detail")
                with clip.open(encoding="utf8") as stream:
                    check(next(stream).strip() == "CUBERIG_CLIP 2" and next(stream).strip() == "clip " + row["clip"]
                          and json.loads(next(stream).removeprefix("source ")) == src, f"{rel}: clip/source identity mismatch")
        except Exception as exc:
            raise ValueError(f"{rel}: {exc}") from exc
    summary = dict(sources=len(files), uniqueSourceHashes=len(set(hashes.values())), archiveCopies=mirrors,
                   packs=len({p.parent for p in files.values()}), mappedBodyBones=len(core),
                   mappedDetailBones=len(DETAIL), verifiedProducts=0 if args.source_only else len(indexed),
                   durationRange=[shortest, longest], varyingClips=dict(counts),
                   rotatingClipCountBySourceBone=dict(sorted(changed.items())))
    print(json.dumps(summary, ensure_ascii=True))
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(summary, ensure_ascii=True, indent=2) + "\n", encoding="utf8")


if __name__ == "__main__":
    main()
