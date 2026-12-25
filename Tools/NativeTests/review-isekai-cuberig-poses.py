"""Independently verify sealed Isekai neutral walk/run pose and image pairs.

The Blender oracle measures original FBX bone angles in the CubeRig axes.
Compare unit segment vectors to ignore deliberate retargeted bone lengths.
Horizontal root motion is removed by the in-place test host. Compare hip
height, and then compare all 21 model-space body joints to their draw witness.
"""

import argparse
import hashlib
import json
import math
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[2]
SOURCES = {
    "walk": "Res/template/Ambient Life/male_walking.fbx",
    "run": "Res/Model/AnimationAssetLibrary/Action Adventure Pack/running.fbx",
}
CLIPS = {
    "walk": "Res/Gameplay/CubeRig/Clips/ambient/male_walking.cuberigclip",
    "run": "Res/Gameplay/CubeRig/Library/Clips/action_adventure_pack/running.cuberigclip",
}
CLIP_IDS = {"walk": "ambient_male_walking", "run": "lib_action_adventure_pack_running"}
RIG_SPEC = "Res/Gameplay/CubeRig/cube_rig_v1_spec.json"
SIDES = ("Left", "Right")
CHAINS = (("Clavicle", "Shoulder"), ("Shoulder", "Elbow"), ("Elbow", "Wrist"),
          ("Hip", "Knee"), ("Knee", "Ankle"), ("Ankle", "FootSocket"))
EDGES = {(side + a, side + b) for side in SIDES for a, b in CHAINS}
BODY = {"Hips", "Spine", "Chest", "Neck", "Head"} | {
    side + joint for side in SIDES for joint in
    ("Clavicle", "Shoulder", "Elbow", "Wrist", "Hip", "Knee", "Ankle", "Foot")
}
SAMPLE_HZ = 60
TIME_EPSILON_S = 0.00005
DISPLAY_EPSILON_M = 0.0001
# Match the library's authored-key parity test. Between authored keys the
# track interpolants differ; 0.025 unit chord is about 1.43 degrees (9 mm on
# a 0.36 m segment). This tolerance never applies to the sample-to-draw join.
KEY_CHORD = 0.0025
KEY_HEIGHT_M = 0.00025
INTERPOLATION_CHORD = 0.025
INTERPOLATION_HEIGHT_M = 0.002


class MissingEvidence(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise ValueError(message)


def positive_integer(value):
    return type(value) is int and value > 0


def finite(value):
    return type(value) in (int, float) and math.isfinite(value)


def same_time(a, b):
    return finite(a) and finite(b) and abs(a - b) <= TIME_EPSILON_S


def checked_vector(values, size, name):
    require(isinstance(values, list) and len(values) == size and all(map(finite, values)),
            f"invalid {name}")
    return values


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def hex_digest(value):
    require(isinstance(value, str) and re.fullmatch("[a-fA-F0-9]{64}", value), "invalid SHA256")
    return value.lower()


def json_object(data):
    def unique_pairs(pairs):
        result = dict(pairs)
        require(len(result) == len(pairs), "duplicate JSON key")
        return result

    result = json.loads(data.decode("utf-8-sig"), object_pairs_hook=unique_pairs)
    require(isinstance(result, dict), "expected JSON object")
    return result


def pinned_file(run, path, digest, limit):
    require(isinstance(path, str) and path, "missing pinned file path")
    file = (run / path).resolve(strict=True)
    require(file.is_relative_to(run) and file.is_file(), f"file outside sealed run: {path}")
    require(0 < file.stat().st_size <= limit, f"invalid file size: {path}")
    data = file.read_bytes()
    require(sha256(data) == hex_digest(digest), f"file SHA256 mismatch: {path}")
    return data


def read_oracle(path, source_hash):
    data = path.read_bytes()
    rows = data.decode("ascii").splitlines()
    require(rows[0] == f"sha256 {source_hash}", f"oracle source changed: {path.name}")
    kind, scope, length = rows[1].split()
    require((kind, scope) == ("reference", "all"), f"dense original samples required: {path.name}")
    frames = []
    for line in rows[2:]:
        code, *values = line.split()
        if code == "F":
            timestamp = float(values[0])
            require(same_time(timestamp, len(frames) / SAMPLE_HZ), "oracle is not on the native time grid")
            frames.append({"time": timestamp, "height": None, "directions": {}})
        elif code == "H":
            require(frames[-1]["height"] is None, "duplicate oracle hip")
            frames[-1]["height"] = checked_vector(list(map(float, values)), 3, "oracle hip")[1]
        elif code == "D":
            edge = tuple(values[:2])
            direction = checked_vector(list(map(float, values[2:])), 3, "oracle segment")
            require(edge in EDGES and edge not in frames[-1]["directions"], "invalid oracle segment map")
            require(abs(math.hypot(*direction) - 1) <= 0.00001, "nonunit oracle segment")
            frames[-1]["directions"][edge] = direction
        else:
            require(code in {"P", "R"}, f"unknown oracle row: {code}")
    require(len(frames) == int(length) and len(frames) > 1 and all(
        frame["height"] is not None and frame["directions"].keys() == EDGES for frame in frames
    ), "incomplete oracle samples")
    return frames, sha256(data)


def root_key_times(path):
    lines = path.read_text(encoding="utf-8").splitlines()
    start = lines.index("node Root") + 1
    end = lines.index("endnode", start)
    keys = [float(line.split()[1]) for line in lines[start:end]]
    require(len(keys) > 1 and keys[0] == 0 and all(a < b for a, b in zip(keys, keys[1:])),
            "invalid CubeRig root timing")
    return keys


def xyz_map(value, name):
    require(isinstance(value, dict) and value.keys() >= BODY, f"missing {name} body joints")
    return {node: checked_vector(value[node], 3, f"{name}:{node}") for node in BODY}


def source_direction(joints, a, b):
    # Battlefield model uses Left/RightFoot for the authored toe socket.
    b = b.removesuffix("Socket")
    delta = [j - i for i, j in zip(joints[a], joints[b])]
    length = math.hypot(*delta)
    require(length > 1e-6, f"collapsed pose segment: {a} to {b}")
    return [d / length for d in delta]


def measure_pose(row, gait, oracle, key_times, rig_hip_rest_height):
    pose = row["cubeRigPose"]
    require(pose.get("clipPath") == CLIPS[gait] and pose.get("sourceFbx") == SOURCES[gait],
            "native pose references a different clip/source")
    require(pose.get("space") == "root_local_model_meters_horizontal_root_removed", "unknown native pose space")
    require(row["clipName"] == CLIP_IDS[gait], "different clip actually presented")
    require(positive_integer(pose.get("submittedMatrices")), "no player render submission witness")
    require(isinstance(row.get("paletteHash"), str) and row["paletteHash"].isdigit()
            and int(row["paletteHash"]) > 0, "missing pose signature")
    time = pose["sampleSeconds"]
    require(same_time(time, row["clipSampleTime"]), "presentation sample time != native pose time")
    sample = round(time * SAMPLE_HZ)
    require(0 <= sample < len(oracle) and same_time(time, oracle[sample]["time"]),
            "no original FBX sample at native pose time")
    require(sample == row["tick"] % (len(oracle) - 1), "presented source sample does not follow the fixed step")
    reference = oracle[sample]
    original_key = sample % 2 == 0
    shared_key = original_key and any(same_time(time, key) for key in key_times)
    raw = xyz_map(pose["rawJoints"], "raw")
    drawn = xyz_map(pose["displayJoints"], "drawn")
    chord_errors = {f"{a}->{b}": math.dist(source_direction(raw, a, b), direction)
                    for (a, b), direction in reference["directions"].items()}
    segment, chord = max(chord_errors.items(), key=lambda segment: segment[1])
    # The legacy ambient bake has no detail sidecar and uses the first
    # authored pose as its vertical origin. The library run preserves its
    # first pose's height relative to the original FBX bind (see the baker).
    origin_offset = rig_hip_rest_height - oracle[0]["height"] if gait == "walk" else 0
    expected_height = reference["height"] + origin_offset
    height_error = abs(raw["Hips"][1] - expected_height)
    joint, display_error = max(((joint, math.dist(raw[joint], drawn[joint])) for joint in sorted(BODY)),
                               key=lambda point: point[1])
    chord_gate = KEY_CHORD if shared_key else INTERPOLATION_CHORD
    height_gate = KEY_HEIGHT_M if shared_key else INTERPOLATION_HEIGHT_M
    return {
        "gait": gait, "epoch": row["epoch"], "tick": row["tick"], "frameId": row["frameId"],
        "sampleSeconds": time, "sampleKind": "shared_key" if shared_key else "interpolated",
        "bodyJoints": len(BODY), "sourceSegments": len(EDGES),
        "maximumSegment": segment, "maximumDirectionChord": chord,
        "maximumDirectionDegrees": math.degrees(2 * math.asin(min(1, chord / 2))),
        "hipOrigin": "take_start" if gait == "walk" else "source_bind",
        "authoredOriginOffsetMeters": origin_offset,
        "originalNormalizedHipMeters": reference["height"],
        "expectedRetargetedHipMeters": expected_height,
        "nativeHipMeters": raw["Hips"][1],
        "hipHeightErrorMeters": height_error,
        "directionChordLimit": chord_gate, "hipHeightLimitMeters": height_gate,
        "maximumDisplayJoint": joint, "maximumDisplayJointErrorMeters": display_error,
        "sourcePosePass": chord <= chord_gate and height_error <= height_gate,
        "displayPosePass": display_error <= DISPLAY_EPSILON_M,
    }


def capture_group(manifest, name):
    group = manifest.get(name, {})
    if isinstance(group, dict):
        group = list(group.values())
    require(isinstance(group, list) and all(isinstance(row, dict) for row in group), f"invalid {name}")
    return group


def verify_image(run, capture, row, clean):
    layer = "scene_color" if clean else "developer_composite"
    keys = ("sessionId", "frameId", "epoch", "tick", "view")
    require(all(capture[key] == row[key] for key in keys), "capture and native present disagree")
    require(capture["clean"] is clean and row["clean"] is clean and capture["layer"] == layer,
            "capture layer and native overlay disagree")
    require(row["overlay"] == ("none" if clean else "bones"), "wrong native skeleton overlay")
    if "presentQpc" in capture:
        require(capture["presentQpc"] == row["qpc"], "capture QPC and native present disagree")
    image = pinned_file(run, capture["path"], capture["sha256"], 32 * 1024 * 1024)
    require(image[:8] == b"\x89PNG\r\n\x1a\n" and image[12:16] == b"IHDR", "invalid PNG")
    width = int.from_bytes(image[16:20], "big")
    height = int.from_bytes(image[20:24], "big")
    require(width > 0 and height > 0 and (width, height) == (capture["width"], capture["height"]),
            "PNG dimensions disagree with capture")

    receipt = json_object(pinned_file(run, capture["adapterReceipt"], capture["adapterReceiptSha256"], 1024 * 1024))
    require(receipt["ok"] is True and receipt["payload"]["status"] == "Completed",
            "Adapter did not complete capture")
    output = receipt["payload"]["outputJson"]
    source = output["animationTestSource"]
    require(source["schema"] == "ai.native.animation_test_source_frame.v1"
            and source["scene"] == "Isekai.CubeRigAnimationTest"
            and all(source[key] == row[key] for key in keys)
            and source["overlay"] == row["overlay"]
            and source["poseHash"] == row["paletteHash"] == capture["poseHash"],
            "Adapter receipt does not bind native source present")
    require(output["captureLayer"] == layer and output["requestedPurposeSatisfied"] is True
            and output["fullSourceFrameCovered"] is True
            and output["aspectFitPreserved"] is True and output["upperLeftCropRejected"] is True
            and output["captureFrameId"] == row["frameId"]
            and (output["captureWidth"], output["captureHeight"]) == (width, height)
            and hex_digest(output["imageSha256"]) == hex_digest(capture["sha256"]),
            "Adapter output does not bind image and scope")
    if clean:
        require(row["cubeRigPose"]["skeletonLines"] == 0 and all(output[key] is False for key in (
            "containsGameUi", "containsDeveloperUi", "containsSpatialSemanticOverlay", "animationOverlayDrawn",
        )), "clean image contains an overlay")
    else:
        require(row["cubeRigPose"]["skeletonLines"] == len(BODY) - 1
                and output["animationOverlayDrawn"] is True and output["containsGameUi"] is False
                and output["containsDeveloperUi"] is True,
                "developer image lacks the actual drawn skeleton")
    return source


def verify_pair(clean, bones, clean_capture, bones_capture):
    require((clean["sessionId"], clean["epoch"], clean["tick"], clean["view"]) ==
            (bones["sessionId"], bones["epoch"], bones["tick"], bones["view"]),
            "clean and bones captures are not the same locked simulation step")
    require(clean["frameId"] != bones["frameId"] and clean["paletteHash"] == bones["paletteHash"]
            and hex_digest(clean_capture["sha256"]) != hex_digest(bones_capture["sha256"]),
            "capture pair lacks distinct images of the same pose")
    first, second = clean["cubeRigPose"], bones["cubeRigPose"]
    require(same_time(first["sampleSeconds"], second["sampleSeconds"]), "sample changed with overlay")
    for key, size in (("cameraView", 16), ("cameraEye", 3), ("cameraTarget", 3), ("rootMatrix", 16)):
        left, right = (checked_vector(pose[key], size, key) for pose in (first, second))
        require(math.dist(left, right) <= 1e-6, f"{key} changed with overlay")
    require(math.dist(first["cameraEye"], first["cameraTarget"]) >= 0.1, "camera has no usable viewing distance")
    for field in ("rawJoints", "displayJoints"):
        left, right = (xyz_map(pose[field], field) for pose in (first, second))
        require(all(math.dist(left[node], right[node]) <= DISPLAY_EPSILON_M for node in BODY),
                f"{field} changed with overlay")


def verify_controls(rows):
    paused = False
    pending = None
    advanced = False
    view = None
    step_witnesses, locked_frames = {}, set()
    for row in rows:
        tag = row["kind"]
        if tag in {"session", "reset"}:
            paused, pending, advanced, view = False, None, False, None
        elif tag == "control" and row.get("accepted") is True:
            command = row["command"]
            if command == "pause":
                paused = True
            elif command in {"play", "advance"}:
                paused = False
            elif command == "view":
                view = row["argument"]
            elif command == "step" and paused:
                require(pending is None, "second single step requested before first was presented")
                pending, advanced = row, False
        elif tag == "step" and row["tick"] > 0 and paused:
            require(pending is not None and not advanced and row["epoch"] == pending["epoch"]
                    and row["tick"] == pending["tick"] + 1, "paused clock advanced by more than one step")
            advanced = True
        elif tag == "present":
            if advanced:
                require(row["epoch"] == pending["epoch"] and row["tick"] == pending["tick"] + 1,
                        "actual present does not show the single step")
                step_witnesses.setdefault(row["epoch"], []).append({
                    "controlSequence": pending["sequence"], "tickBefore": pending["tick"],
                    "tickAfter": row["tick"], "actualPresentFrameId": row["frameId"],
                })
                pending, advanced = None, False
            if paused and row["view"] == view:
                locked_frames.add(row["frameId"])
    if pending is not None or not step_witnesses:
        raise MissingEvidence("no complete pause and single-step witness")
    return step_witnesses, locked_frames


def review_run(location, oracle_dir):
    run = location.resolve(strict=True)
    manifest = json_object((run / "animation-test.run.json").read_bytes())
    require(manifest["schema"] == "ai.native.animation_test.run.v1", "unexpected sealed run schema")
    trace = manifest["trace"]
    rows = [json_object(line) for line in pinned_file(run, trace["path"], trace["sha256"], 128 * 1024 * 1024).splitlines()]
    require(rows and rows[0]["kind"] == "session" and rows[-1]["kind"] == "stopped",
            "native session wasn't sealed and stopped")
    session = manifest["sessionId"]
    require(all(row["sessionId"] == session for row in rows) and rows[0]["processId"] == manifest["processId"],
            "native run and process mismatch")
    require(rows[0]["schema"] == "ai.native.animation_test.v1" and rows[0]["tickHz"] == SAMPLE_HZ,
            "unexpected native locomotion schema or clock")
    require(manifest["cleanup"]["processGone"] is True and manifest["cleanup"]["protectedFilesUnchanged"] is True
            and rows[-1]["sessionClosed"] is True and rows[-1]["temporaryEntityCount"] == 0
            and not rows[-1].get("firstFailure"), "native cleanup or protected file verification failed")
    assets = {item["id"]: hex_digest(item["sha256"]) for item in manifest["assets"]}
    require(len(assets) == len(manifest["assets"]), "duplicate manifest asset")
    step_witnesses, locked_frames = verify_controls(rows)
    epochs, steps, presents = {}, {}, {}
    for row in rows:
        kind = row["kind"]
        if kind in {"session", "reset"}:
            require(row["mode"] == "asset" and row["caseId"] in SOURCES, "expected neutral walk or run epoch")
            require(row["epoch"] not in epochs, "duplicate epoch")
            epochs[row["epoch"]] = row
        elif kind == "step":
            key = (row["epoch"], row["tick"])
            require(key not in steps and same_time(row["simTime"], row["tick"] / SAMPLE_HZ), "invalid fixed-step clock")
            steps[key] = row
        elif kind == "present":
            require(row["frameId"] not in presents, "duplicate native present")
            presents[row["frameId"]] = row

    original = {}
    rig_spec = json_object((ROOT / RIG_SPEC).read_bytes())
    rest_height = {}
    for node in rig_spec["nodes"]:
        rest_height[node["name"]] = rest_height.get(node.get("parent"), 0) + node["position"][1]
    for gait in {row["caseId"] for row in epochs.values()}:
        evidence_assets = [SOURCES[gait], CLIPS[gait], RIG_SPEC]
        if gait == "run":
            evidence_assets.append(str(Path(CLIPS[gait]).with_suffix(".cubedetail").as_posix()))
        for asset in evidence_assets:
            require(assets.get(asset) == sha256((ROOT / asset).read_bytes()), f"unbound or changed asset: {asset}")
        path = oracle_dir / f"{gait}.ref"
        frames, digest = read_oracle(path, assets[SOURCES[gait]])
        original[gait] = (frames, digest, root_key_times(ROOT / CLIPS[gait]))

    clean_groups, bones_groups = {}, {}
    for clean, groups, name in ((True, clean_groups, "evidence"), (False, bones_groups, "developerEvidence")):
        for item in capture_group(manifest, name):
            frame = presents[item["frameId"]]
            epoch = epochs[frame["epoch"]]
            step = steps[(frame["epoch"], frame["tick"])]
            require(step["actorId"] == epoch["actorId"], "fixed step actor does not bind requested model")
            require(same_time(step["clipStateTime"], frame["clipSampleTime"]),
                    "native step sample time does not bind presented pose")
            source = verify_image(run, item, frame, clean)
            require(source["actorId"] == epoch["actorId"], "capture actor is not the native test player")
            key = (frame["epoch"], frame["tick"], frame["view"])
            groups.setdefault(key, []).append((frame, item))

    observations = []
    for key in sorted(clean_groups.keys() & bones_groups.keys()):
        clean, clean_capture = clean_groups[key][0]
        bones, bones_capture = bones_groups[key][0]
        verify_pair(clean, bones, clean_capture, bones_capture)
        if key[0] not in step_witnesses or {clean["frameId"], bones["frameId"]} - locked_frames:
            raise MissingEvidence("pair lacks explicit fixed-view and paused single-step receipts in its epoch")
        gait = epochs[key[0]]["caseId"]
        frames, oracle_hash, keys = original[gait]
        clean_pose = measure_pose(clean, gait, frames, keys, rest_height["Hips"])
        bones_pose = measure_pose(bones, gait, frames, keys, rest_height["Hips"])
        observations.append({
            "gait": gait, "lockedView": key[2], "oracleSha256": oracle_hash,
            "clean": {"image": clean_capture["path"], "pose": clean_pose},
            "bones": {"image": bones_capture["path"], "pose": bones_pose},
        })
    if not observations:
        raise MissingEvidence("no clean/skeleton image pair at the same fixed step")
    for gait in original:
        if not any(pair["gait"] == gait for pair in observations):
            raise MissingEvidence(f"no matched image pair for {gait}")
    return {"run": str(run), "sessionId": session, "buildSha256": hex_digest(manifest["buildSha256"]),
            "nativeSingleSteps": step_witnesses, "pairs": observations}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--oracle", type=Path, required=True, help="folder containing both independent Blender refs")
    parser.add_argument("runs", type=Path, nargs="+", help="one sealed directory for each gait, or one containing both")
    args = parser.parse_args()
    result = {"schema": "isekai.animation_pose_comparison.v1"}
    try:
        runs = [review_run(run, args.oracle) for run in args.runs]
        require(len({run["buildSha256"] for run in runs}) == 1, "walk and run use different builds")
        pairs = [pair for run in runs for pair in run["pairs"]]
        if {pair["gait"] for pair in pairs} != set(SOURCES):
            raise MissingEvidence("both actual gaits are required")
        poses = [pair[layer]["pose"] for pair in pairs for layer in ("clean", "bones")]
        source_pass = all(pose["sourcePosePass"] for pose in poses)
        display_pass = all(pose["displayPosePass"] for pose in poses)
        result.update({"status": "passed" if source_pass and display_pass else "failed", "runs": runs,
                       "sourcePosePassed": source_pass, "sampleToDisplayPassed": display_pass,
                       "sampleToDisplayToleranceMeters": DISPLAY_EPSILON_M,
                       "sourceScope": "12 unit limb directions and normalized hip height, in-place raw sample",
                       "displayScope": "21 model-local body joints consumed by presented player draw",
                       "excluded": ["axial bone roll", "in-motion foot slip and support", "texture/skin quality"]})
    except (MissingEvidence, FileNotFoundError, KeyError) as error:
        result.update({"status": "incomplete", "reason": str(error)})
    except (OSError, ValueError, IndexError, TypeError, OverflowError) as error:
        result.update({"status": "failed", "reason": str(error)})
    print(json.dumps(result, ensure_ascii=False, indent=2, allow_nan=False))
    return {"passed": 0, "incomplete": 2, "failed": 3}[result["status"]]


if __name__ == "__main__":
    raise SystemExit(main())
