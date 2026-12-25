"""Export the verified Mixamo Mannequin comparison poses without rendering or saving Blender data."""

import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import sys

import bpy
from bpy_extras.object_utils import world_to_camera_view


PROJECT_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_REFERENCE = PROJECT_ROOT / '.codex-work/isekai-mixamo-reference-20261128'
OFFICIAL_FBX_SHA256 = '370563952333602e8b06d8d01e7975553f7f8916602debe276e1c58c65e21889'
FRAMES_PER_SECOND = 30
SAMPLE_HZ = 60
GAIT_SAMPLES = {'walk': 63, 'run': 43}
CAPTURE_STEPS = {14, 20}


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def verified_file(directory, name, expected_hash):
    path = (directory / name).resolve()
    if not path.is_relative_to(directory) or digest(path) != expected_hash:
        raise ValueError(f'File does not match its comparison receipt: {name}')
    return path


def canonical(name):
    return name.rsplit(':', 1)[-1]


def hierarchy(rig):
    return [dict(id=canonical(bone.name), name=bone.name,
                 parent=canonical(bone.parent.name) if bone.parent else None)
            for bone in rig.pose.bones]


def pose_heads(rig):
    evaluated = rig.evaluated_get(bpy.context.evaluated_depsgraph_get())
    return {canonical(bone.name): evaluated.matrix_world @ bone.head for bone in evaluated.pose.bones}


def set_step(scene, step):
    scene.frame_set(1 + step // 2, subframe=(step % 2) / 2)
    bpy.context.view_layer.update()


def png_dimensions(path):
    with path.open('rb') as stream:
        data = stream.read(24)
    if len(data) != 24 or data[:16] != b'\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR':
        raise ValueError(f'Invalid comparison PNG header: {path.name}')
    return struct.unpack('>II', data[16:24])


def capture_projection(scene, camera_origin, camera_hips, joints, capture, reference):
    image = verified_file(reference, capture['file'], capture['sha256'])
    width, height = png_dimensions(image)
    render = scene.render
    if (width, height) != (render.resolution_x * render.resolution_percentage // 100,
                           render.resolution_y * render.resolution_percentage // 100) or render.use_border:
        raise ValueError(f'Capture dimensions differ from the saved full render: {image.name}')
    camera = scene.camera
    camera.location = camera_origin
    camera.location.x += joints['Hips'].x - camera_hips.x
    camera.location.y += joints['Hips'].y - camera_hips.y
    bpy.context.view_layer.update()
    projected = {key: world_to_camera_view(scene, camera, point) for key, point in joints.items()}
    if not all(math.isfinite(p.x) and math.isfinite(p.y) and p.z > 0 for p in projected.values()):
        raise ValueError(f'Projection is invalid for {image.name}')
    return dict(path=image.relative_to(reference).as_posix(), sha256=capture['sha256'],
                width=width, height=height, view=capture['view'],
                screen={key: [p.x, 1 - p.y] for key, p in projected.items()})


def read_gait(gait, sample_count, receipt, reference, bones):
    source = receipt['verification'][gait]
    verified_file(PROJECT_ROOT, source['source'], source['sourceSha256'])
    scene = bpy.data.scenes[f'Official Mannequin - {gait.title()}']
    bpy.context.window.scene = scene
    (rig,) = [obj for obj in scene.objects if obj.type == 'ARMATURE']
    render = scene.render
    expected_range = (1, 1 + (sample_count - 1) / 2)
    if (hierarchy(rig) != bones or render.fps / render.fps_base != FRAMES_PER_SECOND
            or (scene.frame_start, scene.frame_end) != expected_range
            or tuple(rig.animation_data.action.frame_range) != expected_range
            or (source['startFrame'], source['endFrame']) != expected_range
            or source['sourceSamples60Hz'] != sample_count):
        raise ValueError(f'Unexpected saved rig or source time grid for {gait}')

    captures = [record for record in receipt['captures'] if record['case'] == gait]
    captures_by_step = {record['sourceTick60Hz']: record for record in captures}
    if len(captures) != len(CAPTURE_STEPS) or captures_by_step.keys() != CAPTURE_STEPS:
        raise ValueError(f'Missing or duplicate capture steps for {gait}')
    if scene.camera.data.type != 'ORTHO' or scene.frame_current != 8 or scene.frame_subframe != 0:
        raise ValueError(f'Expected the saved orthographic left camera at step 14 for {gait}')
    camera_origin = scene.camera.location.copy()
    camera_hips = pose_heads(rig)['Hips']
    if not (math.isclose(camera_origin.x - camera_hips.x, 4.0, abs_tol=1e-6)
            and math.isclose(camera_origin.y, camera_hips.y, abs_tol=1e-6)
            and math.isclose(camera_origin.z, 1.31, abs_tol=1e-6)):
        raise ValueError(f'The saved reference camera does not match the original left framing for {gait}')
    (floor_object,) = [obj for obj in scene.objects if obj.name.startswith('Neutral stage floor')]
    floor = floor_object.matrix_world.translation.z
    if not math.isclose(floor, -0.035, abs_tol=1e-6):
        raise ValueError(f'The reference floor height changed for {gait}')

    steps = []
    projections = {}
    for step in range(sample_count):
        set_step(scene, step)
        joints = pose_heads(rig)
        hips = joints['Hips']
        # Blender to game basis matches export-cuberig-source-oracle.py.
        points = {key: [hips.x - p.x, p.z - floor, hips.y - p.y] for key, p in joints.items()}
        if not all(math.isfinite(value) for p in points.values() for value in p):
            raise ValueError(f'Non-finite joint in {gait} at step {step}')
        steps.append(dict(step=step, timeSec=step / SAMPLE_HZ, sourceJoints=points))
        if step in captures_by_step:
            capture = captures_by_step[step]
            if (capture['view'] != 'left' or capture['sourceSeconds'] != step / SAMPLE_HZ
                    or capture['sourceFrame30Hz'] != 1 + step / 2):
                raise ValueError(f'Mismatched original capture phase for {gait} at step {step}')
            projections[str(step)] = capture_projection(scene, camera_origin, camera_hips, joints, capture, reference)
    return dict(sourceSha256=source['sourceSha256'], frames=steps, captures=projections)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, default=DEFAULT_REFERENCE,
                        help='Directory of the verified Blender comparison, official FBX, and original screenshots')
    parser.add_argument('--output', type=Path, help='Destination for a new JSON file beside the original captures')
    args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else [])
    reference = args.reference.resolve()
    output = args.output.resolve() if args.output else reference / 'official-mannequin-joints.json'
    if output.parent != reference:
        parser.error('--output must keep the JSON beside the original captures it references')
    receipt_path = reference / 'official-mannequin-comparison.json'
    receipt_bytes = receipt_path.read_bytes()
    receipt = json.loads(receipt_bytes)
    if (receipt['schema'] != 'isekai.mixamo.official_source_comparison.v1'
            or receipt['officialModel']['sha256'] != OFFICIAL_FBX_SHA256):
        raise ValueError('Expected the verified official Mixamo Mannequin comparison receipt')
    verified_file(reference, receipt['officialModel']['originalFile'], OFFICIAL_FBX_SHA256)
    blend = verified_file(reference, receipt['blendFile'], receipt['blendSha256'])
    bpy.ops.wm.open_mainfile(filepath=str(blend), load_ui=False, use_scripts=False)
    rest = bpy.data.scenes['Official Mannequin - Rest']
    (rig,) = [obj for obj in rest.objects if obj.type == 'ARMATURE']
    bones = hierarchy(rig)
    names = {bone['id'] for bone in bones}
    if (len(bones) != 65 or len(names) != 65 or receipt['officialModel']['boneCount'] != 65
            or [bone['id'] for bone in bones if bone['parent'] is None] != ['Hips']
            or any(bone['parent'] not in names for bone in bones if bone['parent'] is not None)):
        raise ValueError('Unexpected official Mannequin joint hierarchy')
    result = dict(schema='isekai.mixamo.official_comparison_joints.v1',
                  referenceSha256=OFFICIAL_FBX_SHA256, blendSha256=receipt['blendSha256'],
                  receiptSha256=hashlib.sha256(receipt_bytes).hexdigest(), sampleHz=SAMPLE_HZ,
                  axes='Game XYZ in metres. Recentered Hips X/Z per sample, Y relative to the comparison stage floor.',
                  screenAxes='Normalized original image coordinates. Origin top left, X right, Y down.',
                  bones=bones,
                  gaits={name: read_gait(name, count, receipt, reference, bones)
                         for name, count in GAIT_SAMPLES.items()})
    content = json.dumps(result, allow_nan=False, separators=(',', ':')) + '\n'
    with output.open('x', encoding='utf-8', newline='\n') as stream:
        stream.write(content)
    print(f'{output.resolve()}: {sum(GAIT_SAMPLES.values())} samples, {len(bones)} bones, 4 original capture projections')


if __name__ == '__main__':
    main()
