"""Offline reference only: sample the original skeleton, not the retargeter.

blender -b -t 1 --python-exit-code 1 --python <this.py> -- --output <temporary folder>
Emits independent model-space samples for each FBX; never writes game assets.
Run the native validator with this output directory to compare these coordinates
to the actual product reader, interpolation and FK matrices.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import sys

import bpy
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "Res/Model/AnimationAssetLibrary"
NEUTRAL_SOURCES = {
    "walk": ROOT / "Res/template/Ambient Life/male_walking.fbx",
    "run": SOURCE / "Action Adventure Pack/running.fbx",
}


def export(path, out, by_source, rest, dense, sample_hz=None):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=str(path))
    (arm,) = [o for o in bpy.context.scene.objects if o.type == "ARMATURE"]
    (action,) = bpy.data.actions
    if arm.animation_data.action != action:
        raise ValueError(f"{path}: source take not bound")
    scene = bpy.context.scene
    fps = float(scene.render.fps) / scene.render.fps_base
    start, end = action.frame_range
    duration = (end-start)/fps
    if sample_hz is None:
        samples = max(2, math.ceil(duration * min(fps,120))+1)
    else:
        intervals = round(duration * sample_hz)
        if abs(duration * sample_hz - intervals) > 1e-5:
            raise ValueError(f"{path}: source take does not end on the {sample_hz} Hz grid")
        samples = max(2, intervals+1)
    bones = {b.name.rsplit(":",1)[-1]:b for b in arm.pose.bones}
    bind = {n:arm.matrix_world @ b.bone.matrix_local for n,b in bones.items()}
    leg = bind["Hips"].translation.z - (bind["LeftFoot"].translation.z + bind["RightFoot"].translation.z)/2
    scale = (rest["Hips"].y - (rest["LeftFootSocket"].y + rest["RightFootSocket"].y)/2) / leg
    first = None
    # This is a change of basis on vectors/matrices, independent of Blender-side
    # quaternion component shortcuts in the product baker.
    B = Matrix(((-1,0,0), (0,0,1), (0,-1,0)))
    # The library has no animated child translations/scales (independently
    # checked in inspect-cuberig-library.py). Each articulated child vector
    # is therefore fixed in the source joint's rest space. Removing the
    # source bind and applying the one static bind alignment gives both
    # swing AND roll, without reconstructing the baker's per-frame aim solve.
    align = {}
    for side in ("Left","Right"):
        for aa,bb,target_tip in (("Shoulder","Arm","Shoulder"),("Arm","ForeArm","Elbow"),
                                 ("ForeArm","Hand","Wrist"),("Hand",None,"HandSocket"),
                                 ("UpLeg","Leg","Knee"),("Leg","Foot","Ankle"),("Foot","ToeBase","FootSocket")):
            a = side+aa
            end_point = bind[side+bb].translation if bb else arm.matrix_world @ bones[a].bone.tail_local
            source_axis = B @ (end_point - bind[a].translation).normalized()
            target_axis = (rest[side+target_tip] - rest[by_source[a]]).normalized()
            align[a] = target_axis.rotation_difference(source_axis).to_matrix()
    def vec(v):
        return " ".join(f"{x:.9g}" for x in v)
    indices = range(samples) if dense else sorted({0, (samples-1)//2, samples-1})
    lines = [f"sha256 {hashlib.sha256(path.read_bytes()).hexdigest()}",
             f"reference {'all' if dense else 'witnesses'} {len(indices)}"]
    for i in indices:
        frac = i/(samples-1)
        frame = start + frac*(end-start)
        scene.frame_set(math.floor(frame), subframe=frame-math.floor(frame))
        transforms = {n:arm.matrix_world @ b.matrix for n,b in bones.items()}
        points = {n:m.translation for n,m in transforms.items()}
        lines.append(f"F {frac * duration:.9g}")
        hips = points["Hips"]
        if first is None:
            first = hips.copy()
        travel = B @ ((hips-first)*scale)
        lines.append("H " + vec((travel.x, rest["Hips"].y+(hips.z-bind["Hips"].translation.z)*scale, travel.z)))
        for side in ["Left","Right"]:
            for a,b in (("Shoulder","Arm"),("Arm","ForeArm"),("ForeArm","Hand"),
                        ("UpLeg","Leg"),("Leg","Foot"),("Foot","ToeBase")):
                v = B @ (points[side+b] - points[side+a]).normalized()
                lines.append(f"D {by_source[side+a]} {by_source[side+b]} {vec(v)}")
        for n,p in points.items():
            if n not in by_source:
                par = bones[n].parent.name.rsplit(":",1)[-1]
                d = B @ ((p - points[par])*scale)
                lines.append(f"P {by_source.get(par,par)} {n} {vec(d)}")
            t = transforms[n].to_quaternion().to_matrix() @ bind[n].to_quaternion().to_matrix().transposed()
            r = B @ t @ B.transposed()
            if n in align:
                r = r @ align[n]
            lines.append(f"R {by_source.get(n,n)} {vec(r.col[0])} {vec(r.col[1])}")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines)+"\n", encoding="ascii")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--output", type=Path, required=True)
    selection = ap.add_mutually_exclusive_group()
    selection.add_argument("--only", default="")
    selection.add_argument("--neutral", action="store_true", help="Export Isekai's real neutral walk/run at 60 Hz")
    ap.add_argument("--witnesses-only", action="store_true", help="Explicit quick start/middle/end mode (not dense proof)")
    args = ap.parse_args(sys.argv[sys.argv.index("--")+1:])
    if args.output.resolve().is_relative_to((ROOT / "Res").resolve()):
        raise ValueError("use a scratch directory, not product assets")
    spec = json.loads((ROOT / "Res/Gameplay/CubeRig/cube_rig_v1_spec.json").read_text(encoding="utf8"))
    by_source = {n["sourceBone"]:n["name"] for n in spec["nodes"] if n["sourceBone"]}
    rest = {}
    for n in spec["nodes"]:
        rest[n["name"]] = rest.get(n["parent"], Vector((0,0,0))) + Vector(n["position"])
    if args.neutral:
        if args.witnesses_only:
            ap.error("--neutral requires a dense source time grid")
        for gait, path in NEUTRAL_SOURCES.items():
            export(path, args.output / f"{gait}.ref", by_source, rest, dense=True, sample_hz=60)
        print("Source-pose oracle exported Isekai neutral walk and run at 60 Hz")
        return
    count = 0
    for path in sorted(SOURCE.rglob("*.fbx")):
        rel = path.relative_to(SOURCE)
        if args.only.casefold() not in rel.as_posix().casefold():
            continue
        export(path, args.output / rel.with_suffix(".ref"), by_source, rest, not args.witnesses_only)
        count += 1
    if not count:
        raise ValueError("no FBX matched")
    print(f"Source-pose oracle exported {count} original FBX files")


if __name__ == "__main__":
    main()
