"""Build a portable retarget comparison from sealed Isekai animation-test evidence."""

import argparse
import base64
import importlib.util
import json
import math
import os
from pathlib import Path
import sys
import tempfile


REVIEWER_PATH = Path(__file__).with_name("review-isekai-cuberig-poses.py")
REVIEWER_SPEC = importlib.util.spec_from_file_location("isekai_pose_review", REVIEWER_PATH)
review = importlib.util.module_from_spec(REVIEWER_SPEC)
REVIEWER_SPEC.loader.exec_module(review)

TOKEN = "__ISEKAI_COMPARISON_DATA__"
MAX_IMAGE_BYTES = 32 * 1024 * 1024
MAX_TRACE_BYTES = 128 * 1024 * 1024


def official_data(reference_dir, poses_path, poses_sha256):
    receipt_bytes = (reference_dir / "official-mannequin-comparison.json").read_bytes()
    receipt = review.json_object(receipt_bytes)
    poses_bytes = poses_path.read_bytes()
    review.require(review.sha256(poses_bytes) == poses_sha256, "official joint export SHA256 does not match the supplied pin")
    poses = review.json_object(poses_bytes)
    review.require(receipt["schema"] == "isekai.mixamo.official_source_comparison.v1"
                   and poses["schema"] == "isekai.mixamo.official_comparison_joints.v1"
                   and poses["sampleHz"] == review.SAMPLE_HZ
                   and poses["receiptSha256"] == review.sha256(receipt_bytes),
                   "official joint export is not bound to the comparison receipt and native clock")
    model = receipt["officialModel"]
    review.require(poses["referenceSha256"] == review.hex_digest(model["sha256"])
                   and poses["blendSha256"] == review.hex_digest(receipt["blendSha256"])
                   and model["weightedVertices"] == model["vertexCount"] > 0,
                   "official model, skin or Blender scene identity changed")
    review.pinned_file(reference_dir, model["originalFile"], model["sha256"], MAX_TRACE_BYTES)
    review.pinned_file(reference_dir, receipt["blendFile"], receipt["blendSha256"], MAX_TRACE_BYTES)
    bones = poses["bones"]
    bone_names = {bone["id"] for bone in bones}
    review.require(len(bone_names) == len(bones) == model["boneCount"]
                   and all(bone["parent"] is None or bone["parent"] in bone_names for bone in bones)
                   and {bone["id"] for bone in bones if bone["parent"] is None} == {"Hips"},
                   "official bone hierarchy is incomplete")
    reference = {
        "name": model["name"], "sha256": model["sha256"], "boneCount": model["boneCount"],
        "blendSha256": receipt["blendSha256"], "receiptSha256": poses["receiptSha256"],
        "posesSha256": review.sha256(poses_bytes), "bindConvention": receipt["bindConvention"],
        "screenshotAlignment": receipt["screenshotAlignment"], "timeMapping": receipt["sourceTimeMapping"],
    }
    return reference, receipt, poses, bone_names


def image_uri(image):
    return "data:image/png;base64," + base64.b64encode(image).decode("ascii")


def capture_images(run, manifest, presents, reviewed_pairs, receipt, action, gait, poses_dir, bone_names):
    source_captures = {capture["sourceTick60Hz"]: capture for capture in receipt["captures"]
                       if capture["case"] == gait and capture["view"] == "left"}
    native_captures = {}
    for group in ("evidence", "developerEvidence"):
        native_captures.update({capture["frameId"]: capture for capture in review.capture_group(manifest, group)})
    locked_pairs = {pair["clean"]["pose"]["tick"]: pair for pair in reviewed_pairs
                    if pair["clean"]["pose"]["epoch"] == 0 and pair["lockedView"] == "left"}
    review.require(source_captures.keys() == {int(step) for step in action["captures"]}
                   and source_captures and source_captures.keys() <= locked_pairs.keys(),
                   f"{gait}: unpaired official or native left-view screenshots")
    result = {}
    for step, official in source_captures.items():
        reference = action["captures"][str(step)]
        pair = locked_pairs[step]
        clean = native_captures[pair["clean"]["pose"]["frameId"]]
        bones = native_captures[pair["bones"]["pose"]["frameId"]]
        review.require(reference["path"] == official["file"] and reference["sha256"] == official["sha256"]
                       and review.same_time(official["sourceSeconds"], step / review.SAMPLE_HZ),
                       f"{gait}: changed official screen capture at sample {step}")
        clean_pose = presents[clean["frameId"]]
        bones_pose = presents[bones["frameId"]]
        review.verify_pair(clean_pose, bones_pose, clean, bones)
        review.require(review.same_time(clean_pose["clipSampleTime"], official["sourceSeconds"]),
                       f"{gait}: screen captures do not share a phase at sample {step}")
        source_png = review.pinned_file(poses_dir, reference["path"], reference["sha256"], MAX_IMAGE_BYTES)
        review.require(source_png[:8] == b"\x89PNG\r\n\x1a\n" and source_png[12:16] == b"IHDR"
                       and int.from_bytes(source_png[16:20], "big") == reference["width"] > 0
                       and int.from_bytes(source_png[20:24], "big") == reference["height"] > 0,
                       "official capture is not its recorded PNG shape")
        screen = reference["screen"]
        review.require(screen.keys() == bone_names, "official capture has incomplete joint projections")
        for node, position in screen.items():
            review.checked_vector(position, 2, f"official capture screen:{node}")
        result[step] = {
            "source": image_uri(source_png), "sourceScreen": screen,
            "target": image_uri(review.pinned_file(run, clean["path"], clean["sha256"], MAX_IMAGE_BYTES)),
            "targetBones": image_uri(review.pinned_file(run, bones["path"], bones["sha256"], MAX_IMAGE_BYTES)),
            "cleanFrameId": clean["frameId"], "bonesFrameId": bones["frameId"],
            "sourceSha256": reference["sha256"], "cleanSha256": clean["sha256"], "bonesSha256": bones["sha256"],
            "cleanReceiptSha256": clean["adapterReceiptSha256"], "bonesReceiptSha256": bones["adapterReceiptSha256"],
        }
    return result


def degrees(chord):
    return math.degrees(2 * math.asin(min(1, chord / 2)))


def segment_metrics(raw, drawn, reference_directions, by_bone, gate):
    segments = []
    for start, end in sorted(reference_directions):
        end_name = end.removesuffix("Socket")
        chord = math.dist(review.source_direction(raw, start, end), reference_directions[start, end])
        display_delta_mm = max(math.dist(raw[node], drawn[node]) for node in (start, end_name)) * 1000
        segments.append({
            "id": f"{start}->{end}", "from": start, "to": end_name,
            "sourceFrom": by_bone[start], "sourceTo": by_bone[end_name],
            "errorDeg": degrees(chord), "toleranceDeg": degrees(gate),
            "displayDeltaMm": display_delta_mm, "pass": chord <= gate,
        })
    return segments


def review_gait(run, gait, oracle_dir, oracle_sha256, receipt, poses_dir, action, bone_names, by_bone, rest_height):
    verified = review.review_run(run, oracle_dir)
    review.require({pair["gait"] for pair in verified["pairs"]} == {gait}, f"expected only {gait} in {run}")
    manifest = review.json_object((run / "animation-test.run.json").read_bytes())
    trace = manifest["trace"]
    rows = [review.json_object(line) for line in review.pinned_file(
        run, trace["path"], trace["sha256"], MAX_TRACE_BYTES).splitlines()]
    review.require(rows[0]["epoch"] == 0 and rows[0]["caseId"] == gait
                   and rows[0]["sessionId"] == verified["sessionId"] == manifest["sessionId"]
                   and review.hex_digest(manifest["buildSha256"]) == verified["buildSha256"],
                   f"{gait}: initial native session differs from the independently reviewed run")
    assets = {item["id"]: review.hex_digest(item["sha256"]) for item in manifest["assets"]}
    source_hash = assets[review.SOURCES[gait]]
    official_source = receipt["verification"][gait]
    oracle, oracle_hash = review.read_oracle(oracle_dir / f"{gait}.ref", source_hash)
    review.require(oracle_hash == oracle_sha256, f"{gait}: original FBX oracle SHA256 does not match the supplied pin")
    source_frames = action["frames"]
    review.require(official_source["source"] == review.SOURCES[gait]
                   and official_source["sourceSha256"] == action["sourceSha256"] == source_hash
                   and len(source_frames) == official_source["sourceSamples60Hz"] == len(oracle)
                   and all(pair["oracleSha256"] == oracle_sha256 for pair in verified["pairs"]),
                   f"{gait}: inconsistent original FBX reference or sample count")
    period = len(source_frames) - 1
    actor = rows[0]["actorId"]
    steps = {row["tick"]: row for row in rows if row["epoch"] == 0 and row["kind"] == "step"}
    presents = {row["frameId"]: row for row in rows if row["epoch"] == 0 and row["kind"] == "present"}
    images = capture_images(run, manifest, presents, verified["pairs"], receipt, action, gait, poses_dir, bone_names)
    witnesses = {}
    for row in presents.values():
        if row["view"] != "left" or row["clean"] is not True:
            continue
        sample = round(row["clipSampleTime"] * review.SAMPLE_HZ)
        review.require(0 <= sample < period, f"{gait}: invalid presented sample {sample}")
        witnesses.setdefault(sample, row)
    for sample, capture in images.items():
        witnesses[sample] = presents[capture["cleanFrameId"]]

    frames = []
    key_times = review.root_key_times(review.ROOT / review.CLIPS[gait])
    for sample, source in enumerate(source_frames):
        time, joints = source["timeSec"], source["sourceJoints"]
        review.require(source["step"] == sample and review.same_time(time, oracle[sample]["time"])
                       and joints.keys() == bone_names, f"{gait}: invalid source skeleton sample {sample}")
        for node, position in joints.items():
            review.checked_vector(position, 3, f"official pose:{node}")
        if sample == period:
            # Playback wraps at exactly one clip duration; no matching endpoint exists.
            break
        frame = {"step": sample, "timeSec": time, "sourceJoints": joints, "tick": None,
                 "targetJoints": None, "rawJoints": None, "metrics": None, "segments": []}
        if sample in witnesses:
            row = witnesses[sample]
            pose = row["cubeRigPose"]
            step = steps[row["tick"]]
            review.require(step["actorId"] == actor and row["overlay"] == "none" and pose["skeletonLines"] == 0
                           and review.same_time(step["clipStateTime"], row["clipSampleTime"])
                           and review.same_time(row["clipDuration"], period / review.SAMPLE_HZ),
                           f"{gait}: native pose does not bind fixed step at phase {sample}")
            metrics = review.measure_pose(row, gait, oracle, key_times, rest_height)
            raw = review.xyz_map(pose["rawJoints"], "raw")
            drawn = review.xyz_map(pose["displayJoints"], "drawn")
            frame.update({
                "tick": row["tick"], "epoch": row["epoch"], "actorId": actor, "frameId": row["frameId"],
                "poseHash": row["paletteHash"], "targetJoints": drawn, "rawJoints": raw, "metrics": metrics,
                "segments": segment_metrics(raw, drawn, oracle[sample]["directions"], by_bone,
                                            metrics["directionChordLimit"]),
            })
        if sample in images:
            frame["images"] = images[sample]
        frames.append(frame)

    return {
        "sessionId": verified["sessionId"], "buildSha256": verified["buildSha256"],
        "sourceFbx": review.SOURCES[gait], "sourceSha256": source_hash,
        "clipPath": review.CLIPS[gait], "clipSha256": assets[review.CLIPS[gait]],
        "oracleSha256": oracle_hash, "traceSha256": review.hex_digest(trace["sha256"]),
        "sampleCount": period, "presentCount": len(witnesses), "frames": frames,
    }


def skeleton_map(bone_names):
    spec = review.json_object((review.ROOT / review.RIG_SPEC).read_bytes())
    bones, rest_height = [], {}
    for node in spec["nodes"]:
        rest_height[node["name"]] = rest_height.get(node["parent"], 0) + node["position"][1]
        name = node["name"].removesuffix("Socket")
        if name in review.BODY:
            review.require(node["sourceBone"] in bone_names, f"mapped node absent in official skeleton: {name}")
            bones.append({"id": name, "parent": None if node["parent"] == "Root" else node["parent"],
                          "sourceName": node["sourceBone"], "targetName": name})
    review.require({bone["id"] for bone in bones} == review.BODY and len(bones) == len(review.BODY),
                   "CubeRig mapped skeleton disagrees with native reviewer")
    return bones, rest_height["Hips"]


def write_viewer(template_path, output, data):
    template = template_path.read_text(encoding="utf-8")
    review.require(template.count(TOKEN) == 1, "viewer template must contain exactly one comparison data token")
    payload = json.dumps(data, ensure_ascii=True, allow_nan=False, sort_keys=True, separators=(",", ":"))
    payload = payload.replace("<", "\\u003c").replace(">", "\\u003e").replace("&", "\\u0026")
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", newline="\n", dir=output.parent,
                                         prefix=f".{output.stem}-", suffix=".tmp", delete=False) as handle:
            temporary = Path(handle.name)
            handle.write(template.replace(TOKEN, payload))
        os.replace(temporary, output)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--oracle", type=Path, required=True)
    parser.add_argument("--walk-oracle-sha256", required=True, help="reviewed exporter digest of walk.ref")
    parser.add_argument("--running-oracle-sha256", required=True, help="reviewed exporter digest of run.ref")
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--reference-poses", type=Path, required=True)
    parser.add_argument("--reference-poses-sha256", required=True, help="reviewed exporter digest of the official joint JSON")
    parser.add_argument("--template", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("walk_run_dir", type=Path)
    parser.add_argument("run_run_dir", type=Path)
    args = parser.parse_args()
    try:
        walk, run = args.walk_run_dir.resolve(strict=True), args.run_run_dir.resolve(strict=True)
        oracle, reference_dir = args.oracle.resolve(strict=True), args.reference.resolve(strict=True)
        template, poses = args.template.resolve(strict=True), args.reference_poses.resolve(strict=True)
        output = args.output.resolve()
        review.require(output.suffix.lower() == ".html" and output not in {template, poses}
                       and not any(output.is_relative_to(path) for path in (walk, run, oracle, reference_dir)),
                       "write HTML outside the template, joint export and sealed evidence directories")
        pose_sha256 = review.hex_digest(args.reference_poses_sha256)
        oracle_hashes = {"walk": review.hex_digest(args.walk_oracle_sha256),
                         "run": review.hex_digest(args.running_oracle_sha256)}
        reference, receipt, source, bone_names = official_data(reference_dir, poses, pose_sha256)
        bones, rest_height = skeleton_map(bone_names)
        by_bone = {bone["id"]: bone["sourceName"] for bone in bones}
        gaits = {gait: review_gait(path, gait, oracle, oracle_hashes[gait], receipt, poses.parent, source["gaits"][gait],
                                   bone_names, by_bone, rest_height)
                 for gait, path in (("walk", walk), ("run", run))}
        review.require(gaits["walk"]["buildSha256"] == gaits["run"]["buildSha256"],
                       "walk and run were captured from different builds")
        data = {"schema": "isekai.retarget_comparison.v1", "sampleHz": review.SAMPLE_HZ,
                "reference": reference, "buildSha256": gaits["walk"]["buildSha256"],
                "referenceBones": source["bones"], "bones": bones, "gaits": gaits}
        write_viewer(template, output, data)
    except (OSError, ValueError, TypeError, KeyError, IndexError, AttributeError) as error:
        print(f"Retarget comparison verification failed: {error}", file=sys.stderr)
        return 1

    summary = {gait: {"samples": value["sampleCount"], "presented": value["presentCount"],
                      "missing": [frame["step"] for frame in value["frames"] if frame["tick"] is None],
                      "capturePairs": sum("images" in frame for frame in value["frames"])}
               for gait, value in gaits.items()}
    print(json.dumps({"output": str(output), "gaits": summary}, ensure_ascii=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
