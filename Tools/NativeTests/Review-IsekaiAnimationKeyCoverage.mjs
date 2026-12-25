// Isekai-specific supplement to Workflow animation-test-review: full rendered
// target skeletons at 0%, 5%, …, 100%, each snapped to its nearest 60 Hz GLB key.
// Matched clean images are counted separately and are not required for pose coverage.
// No process launch, control, capture, or write. Stdout is the coverage report.
import { createHash } from 'node:crypto';
import { readFileSync, realpathSync, statSync } from 'node:fs';
import { dirname, isAbsolute, relative, resolve, sep } from 'node:path';
import { fileURLToPath } from 'node:url';
import { weaponAnimationPlan } from './Plan-IsekaiWeaponAnimationAudit.mjs';

const [runPath, caseId, clip, view = 'left', epochText = '0', ...extra] = process.argv.slice(2);
const epoch = Number(epochText);
const root = fileURLToPath(new URL('../../', import.meta.url));
const assetsDir = 'Res/Model/Character/AdventurerBefore/';
const epsilon = 0.000005; // GLB timestamps are float32; native JSON also rounds.
const maxSourceKeys = 361; // Native test bench permits ticks 0–360 inclusive.
const assert = (condition, issue) => { if (!condition) throw new Error(issue); };
const sha256 = bytes => createHash('sha256').update(bytes).digest('hex');
const json = bytes => JSON.parse(bytes.toString('utf8').replace(/^\uFEFF/, ''));
const digits = v => typeof v === 'string' && /^[1-9][0-9]{0,19}$/.test(v);
const matrix = m => Array.isArray(m) && m.length === 16 && m.every(Number.isFinite);
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const sub = (a,b) => a.map((x,i)=>x-b[i]);
const jointPoint = (j,n) => j[n].slice(12,15);
const worldPoint = (m,p) => m.slice(12,15).map((x,i)=>x+p[0]*m[i]+p[1]*m[4+i]+p[2]*m[8+i]);
const angle = (a,b) => {
  const d=a.reduce((s,x,i)=>s+x*b[i],0)/(Math.hypot(...a)*Math.hypot(...b));
  return Number.isFinite(d) ? Math.acos(Math.max(-1,Math.min(1,d)))*180/Math.PI : null;
};
function poseReading(j){
  const p=(side,name)=>jointPoint(j,side+name);
  const reads={};
  for(const side of ['Left','Right']){
    const forearm=sub(p(side,'Wrist'),p(side,'Elbow'));
    reads[side]={
      wristAxisDegrees:angle(forearm,sub(p(side,'HandSocket'),p(side,'Wrist'))),
      elbowAxisDegrees:angle(forearm,sub(p(side,'Elbow'),p(side,'Shoulder'))),
      ankle:p(side,'Ankle'), foot:p(side,'FootSocket'),
    };
  }
  reads.palmSpanMeters=Math.hypot(...sub(p('Left','HandSocket'),p('Right','HandSocket')));
  return reads;
}
function bowReading(p) {
  const string=p.equipmentWorldMatrices.filter(part=>part.partId===68);
  if (string.length!==2) return null;
  const add=(a,b)=>a.map((x,i)=>x+b[i]);
  const scale=(a,s)=>a.map(x=>x*s);
  const end=part=>sub(part.world.slice(12,15),scale(part.world.slice(4,7),.5));
  const a=end(string[0]), b=end(string[1]);
  const hand=worldPoint(p.rootMatrix,jointPoint(p.submittedJointMatrices,'RightHandSocket'));
  return {knotGapMeters:Math.hypot(...sub(a,b)),rightPalmToKnotMeters:Math.hypot(...sub(hand,scale(add(a,b),.5))),
    renderedArrowTip:p.equipmentWorldMatrices.some(part=>part.partId===27)};
}
// Authored GLB-local anchors from Character{LonghaftWeapons,HeavyArms,CloseArms,CompactArms}.h.
// This checks assembly, not hand shape, safe skin clearance, or ownership of damage.
const poleGrips={Spear:[-.32,.14],Staff:[-.08,.17],GreatSword:[0,-.153],Halberd:[.08,-.28],Maul:[0,-.215]};
const nearGrips={FreeSword:-.018,Knife:-.017,DualKnife:-.017,Axe:0};
function mountReading(p,gear) {
  const part=id=>p.equipmentWorldMatrices.find(x=>x.partId===id)?.world;
  const hand=side=>worldPoint(p.rootMatrix,jointPoint(p.submittedJointMatrices,side+'HandSocket'));
  const error=(side,m,anchor)=>m ? Math.hypot(...sub(hand(side),worldPoint(m,anchor))) : null;
  const out={rightPalmToGrip:null,leftPalmToGrip:null};
  const main=part(700);
  if (Object.hasOwn(poleGrips,gear)) {
    const [rear,lead]=poleGrips[gear];
    out.rightPalmToGrip=error('Right',main,[0,rear,0]);
    out.leftPalmToGrip=error('Left',main,[0,lead,0]);
  } else if (Object.hasOwn(nearGrips,gear)) {
    out.rightPalmToGrip=error('Right',main,[0,nearGrips[gear],0]);
    if(gear==='DualKnife') out.leftPalmToGrip=error('Left',part(701),[0,nearGrips[gear],0]);
  } else if(gear==='Crossbow' || gear==='Focus') {
    out.rightPalmToGrip=error('Right',main,gear==='Crossbow'?[0,-.023,-.005]:[0,0,0]);
  } else if(gear==='Bow' || gear==='NiaBow') {
    out.leftPalmToGrip=error('Left',part(23),[0,0,0]);
  } else return null;
  return out;
}
function contained(base, path, limit) {
  assert(typeof path === 'string' && path && !isAbsolute(path), 'invalid_relative_artifact_path');
  const file = realpathSync(resolve(base, path));
  const rel = relative(realpathSync(base), file);
  assert(rel !== '..' && !isAbsolute(rel) && !rel.startsWith('..' + sep), 'artifact_outside_root');
  const info = statSync(file);
  assert(info.isFile() && info.size > 0 && info.size <= limit, 'artifact_size_out_of_range');
  return readFileSync(file);
}
function pinned(base, path, hash, limit) {
  const bytes = contained(base, path, limit);
  assert(sha256(bytes) === hash, 'artifact_sha256_mismatch:' + path);
  return bytes;
}
function glb(bytes) {
  assert(bytes.length >= 28 && bytes.toString('ascii', 0, 4) === 'glTF' &&
    bytes.readUInt32LE(4) === 2 && bytes.readUInt32LE(8) === bytes.length &&
    bytes.toString('ascii', 16, 20) === 'JSON', 'invalid_pinned_glb');
  const end = 20 + bytes.readUInt32LE(12);
  assert(end + 8 <= bytes.length && bytes.readUInt32LE(end + 4) === 0x004e4942 &&
    end + 8 + bytes.readUInt32LE(end) === bytes.length, 'invalid_pinned_glb_bin');
  return { doc: json(bytes.subarray(20, end)), bin: bytes.subarray(end + 8) };
}
function keyTimes({ doc, bin }, name) {
  const matching = doc.animations.filter(animation => animation.name === name);
  assert(matching.length === 1, 'missing_exact_clip_in_pinned_glb');
  const accessors = new Set(matching[0].samplers.map(x => x.input));
  let result;
  for (const id of accessors) {
    const a = doc.accessors[id], v = doc.bufferViews[a.bufferView];
    const start = (v.byteOffset ?? 0) + (a.byteOffset ?? 0);
    const stride = v.byteStride ?? 4;
    assert(a.componentType === 5126 && a.type === 'SCALAR' && !a.sparse &&
      a.count >= 2 && a.count <= maxSourceKeys && stride >= 4 &&
      start >= 0 && start + (a.count - 1) * stride + 4 <= bin.length, 'invalid_pinned_clip_time_track');
    const times = Array.from({ length: a.count }, (_, tick) => bin.readFloatLE(start + tick * stride));
    assert(times.every((seconds, tick) => Math.abs(seconds - tick / 60) <= epsilon),
      'clip_not_authored_on_full_60hz_grid');
    assert(!result || same(result, times), 'clip_sampler_key_times_disagree');
    result = times;
  }
  assert(result, 'clip_has_no_keys');
  return result;
}

try {
  assert(runPath && /^(hero|nia)-[a-z0-9-]+$/.test(caseId ?? '') && clip &&
    ['left', 'right', 'front', 'back'].includes(view) && /^\d+$/.test(epochText) &&
    Number.isSafeInteger(epoch) && !extra.length,
  'usage: node Tools/NativeTests/Review-IsekaiAnimationKeyCoverage.mjs <runDirectory|manifest> <caseId> <exactClip> [view] [epoch]');
  const path = resolve(runPath);
  const manifestPath = statSync(path).isDirectory() ? resolve(path, 'animation-test.run.json') : path;
  const dir = dirname(manifestPath);
  const m = json(readFileSync(manifestPath));
  const nia = caseId.startsWith('nia-'), target = nia ? 'nia-rainpaw' : 'player-wayfarer';
  const rigId = nia ? 'isekai-gltf-nia' : 'isekai-gltf-wayfarer';
  assert(m.schema === 'ai.native.animation_test.run.v1' && m.sessionId && /^[a-f0-9]{64}$/.test(m.buildSha256) &&
    m.modelRequests === 0 && m.cleanup.processGone === true && m.cleanup.sessionClosed === true &&
    m.cleanup.temporaryEntityCount === 0 && m.cleanup.protectedFilesUnchanged === true &&
    m.cleanup.buildUnchanged === true && m.cleanup.nativeExitCode === 0 && !m.cleanup.nativeStopError,
  'sealed_session_or_cleanup_invalid');
  const loadAsset = suffix => {
    const assetPath = assetsDir + target + suffix + '.glb';
    const entries = m.assets.filter(a => a.path === assetPath);
    assert(entries.length === 1, 'pinned_rig_or_motion_missing');
    return glb(pinned(root, assetPath, entries[0].sha256, 32 * 1024 * 1024));
  };
  const plan = weaponAnimationPlan(caseId);
  let keys, sourceKeyFrames;
  if (plan) {
    assert(plan.clip===clip,'case_clip_disagrees_with_weapon_catalog');
    const entries=m.assets.filter(a=>a.path===plan.file);
    assert(entries.length===1 && entries[0].sha256===plan.sha256,'pinned_weapon_motion_missing_or_changed');
    keys=Array.from({length:plan.finalTick+1},(_,tick)=>Math.min(tick/60,plan.duration));
    sourceKeyFrames=plan.sourceKeys;
  } else {
    keys=keyTimes(loadAsset('-combat-motion'),clip);
    sourceKeyFrames=keys.length;
  }
  const anchorTargets = new Map();
  for (let percent = 0; !plan && percent <= 100; percent += 5) {
    const targetSeconds = keys.at(-1) * percent / 100;
    // Lower key wins exact ties; no search for a nearby frame in the trace.
    const tick = keys.reduce((best, seconds, i) =>
      Math.abs(seconds - targetSeconds) < Math.abs(keys[best] - targetSeconds) ? i : best, 0);
    const snapSeconds = keys[tick] - targetSeconds;
    assert(Math.abs(snapSeconds) <= 1 / 120 + epsilon, 'anchor_snap_exceeds_half_tick');
    if (!anchorTargets.has(tick)) anchorTargets.set(tick, []);
    anchorTargets.get(tick).push({ percent, targetSeconds, snapSeconds });
  }
  if (plan) for (const a of plan.anchors) anchorTargets.set(a.tick,a.percents.map(percent=>({
    percent,targetSeconds:keys.at(-1)*percent/100,snapSeconds:a.sampleSeconds-keys.at(-1)*percent/100
  })));
  const bind = loadAsset('-packed-game').doc;
  const jointNames = [...new Set(bind.skins.flatMap(skin => skin.joints.map(i => bind.nodes[i].name)))].sort();
  assert(jointNames.length === (nia ? 32 : 29) && jointNames.every(name => typeof name === 'string' && name),
    'packed_rig_named_joint_set_invalid');
  const rows = pinned(dir, m.trace.path, m.trace.sha256, 128 * 1024 * 1024)
    .toString('utf8').trim().split(/\r?\n/).map(line => JSON.parse(line));
  assert(rows.every(row => row.sessionId === m.sessionId), 'foreign_trace_session');
  const sessions = rows.filter(row => row.kind === 'session');
  assert(sessions.length === 1 && sessions[0].tickHz === 60 && sessions[0].rigId === rigId &&
    sessions[0].mode === 'asset' && sessions[0].processId === m.processId, 'wrong_native_asset_session');
  const headers = rows.filter(row => (row.kind === 'session' || row.kind === 'reset') && row.epoch === epoch);
  assert(headers.length === 1 && headers[0].caseId === caseId && headers[0].mode === 'asset' &&
    Number.isSafeInteger(headers[0].actorId) && headers[0].actorId > 0, 'wrong_case_or_epoch');
  const steps = new Set(rows.filter(x => x.epoch === epoch && x.kind === 'step' &&
    x.actorId === headers[0].actorId && Math.abs(x.fixedDt - 1 / 60) <= epsilon).map(x => x.tick));
  const cleanPresents = new Map(), anchorPresents = new Map();
  for (const p of rows) {
    if (p.kind !== 'present' || p.epoch !== epoch || p.view !== view || !p.clean || p.overlay !== 'none') continue;
    const pose = p.authoredSkinPose;
    if (!Number.isSafeInteger(p.tick) || !steps.has(p.tick) || !anchorTargets.has(p.tick) ||
        !Number.isSafeInteger(p.frameId) || !digits(p.paletteHash) || p.clipId !== clip || p.clipName !== clip ||
        !Number.isFinite(p.clipSampleTime) || Math.abs(p.clipSampleTime - keys[p.tick]) > epsilon ||
        !Number.isFinite(p.clipDuration) || Math.abs(p.clipDuration - keys.at(-1)) > epsilon ||
        pose?.rigId !== rigId || pose.space !== 'target_gltf_model_meters' || pose.skeletonLines !== 0 ||
        !Number.isFinite(pose.sampleSeconds) || Math.abs(pose.sampleSeconds - keys[p.tick]) > epsilon ||
        !matrix(pose.rootMatrix) || !matrix(pose.cameraView) ||
        !same(Object.keys(pose.submittedJointMatrices ?? {}).sort(), jointNames) ||
        !jointNames.every(name => matrix(pose.submittedJointMatrices[name])) ||
        !Array.isArray(pose.equipmentWorldMatrices) || !pose.equipmentWorldMatrices.length ||
        pose.submittedEquipmentParts !== pose.equipmentWorldMatrices.length ||
        !pose.equipmentWorldMatrices.every(part => Number.isSafeInteger(part.partId) && matrix(part.world))) continue;
    if (plan && !['SwordShield','Bow','NiaBow'].includes(plan.gear) &&
        (!pose.equipmentWorldMatrices.some(part=>part.partId===700) ||
         (plan.gear==='DualKnife' && !pose.equipmentWorldMatrices.some(part=>part.partId===701)))) continue;
    assert(!cleanPresents.has(p.frameId), 'duplicate_native_present_id');
    cleanPresents.set(p.frameId, p);
    if (!anchorPresents.has(p.tick)) anchorPresents.set(p.tick, p);
  }
  const captured = new Map(), rejected = [];
  for (const [id, c] of Object.entries(m.evidence)) {
    if (c.epoch !== epoch || c.view !== view || !anchorTargets.has(c.tick)) continue;
    try {
      const p = cleanPresents.get(c.frameId);
      assert(c.id === id && c.schema === 'ai.native.animation_test.capture.v1' &&
        c.sessionId === m.sessionId && c.clean === true && c.layer === 'scene_color' && p &&
        p.tick === c.tick && p.paletteHash === c.poseHash && p.qpc === c.presentQpc &&
        same(p.authoredSkinPose.cameraView, c.cameraView), 'capture_native_present_mismatch');
      const receipt = json(pinned(dir, c.adapterReceipt, c.adapterReceiptSha256, 1024 * 1024));
      const output = receipt.payload?.outputJson, source = output?.animationTestSource;
      assert(receipt.ok === true && receipt.payload.status === 'Completed' &&
        output.capture === 'engine_render_graph_full_frame' && output.captureLayer === 'scene_color' &&
        output.evidencePurpose === 'clean_scene_review' && output.requestedPurposeSatisfied === true &&
        output.fullSourceFrameCovered === true && output.aspectFitPreserved === true &&
        output.upperLeftCropRejected === true && output.containsGameUi === false && output.containsDeveloperUi === false &&
        output.captureFrameId === c.frameId && output.imageSha256.toLowerCase() === c.sha256 &&
        output.captureWidth === c.width && output.captureHeight === c.height &&
        source?.schema === 'ai.native.animation_test_source_frame.v1' &&
        source.scene === 'Isekai.CubeRigAnimationTest' && source.sessionId === m.sessionId &&
        source.frameId === c.frameId && source.tick === c.tick && source.epoch === epoch &&
        source.view === view && source.rigId === rigId && source.actorId === headers[0].actorId &&
        source.overlay === 'none' && source.poseHash === c.poseHash, 'adapter_source_frame_mismatch');
      const png = pinned(dir, c.path, c.sha256, 16 * 1024 * 1024);
      assert(png.length >= 33 && png.subarray(0, 8).toString('hex') === '89504e470d0a1a0a' &&
        png.toString('ascii', 12, 16) === 'IHDR' && png.readUInt32BE(16) === c.width &&
        png.readUInt32BE(20) === c.height, 'capture_png_dimensions_invalid');
      if (!captured.has(c.tick)) captured.set(c.tick, { frameId: c.frameId, image: c.path });
    } catch (error) {
      rejected.push({ id, tick: c.tick, issue: error.message });
    }
  }
  const expectedTicks = [...anchorTargets.keys()];
  const missingPresentedTicks = expectedTicks.filter(tick => !anchorPresents.has(tick));
  const missingCapturedTicks = expectedTicks.filter(tick => !captured.has(tick));
  const poseCoverageComplete = !missingPresentedTicks.length;
  const imageCoverageComplete = !missingCapturedTicks.length && !rejected.length;
  const ok = poseCoverageComplete && !rejected.length;
  console.log(JSON.stringify({
    ok, caseId, clip, rigId, epoch, view, buildSha256: m.buildSha256,
    sourceKeyFrames, durationSeconds: keys.at(-1), requestedPercentAnchors: 21,
    expectedUniqueAnchors: expectedTicks.length, namedJointsPerAnchor: jointNames.length,
    cleanPresentedAnchors: anchorPresents.size, verifiedImageAnchors: captured.size,
    poseCoverageComplete, imageCoverageComplete, missingPresentedTicks, missingCapturedTicks, rejected,
    anchors: expectedTicks.map(tick => ({
      tick, sourceSeconds: keys[tick], targets: anchorTargets.get(tick),
      poseFrameId: anchorPresents.get(tick)?.frameId ?? null, cleanImage: captured.get(tick) ?? null,
      poseReading: anchorPresents.has(tick) ? poseReading(anchorPresents.get(tick).authoredSkinPose.submittedJointMatrices) : null,
      bowReading: anchorPresents.has(tick) && ['Bow','NiaBow'].includes(plan?.gear)
        ? bowReading(anchorPresents.get(tick).authoredSkinPose) : null,
      gripReading: anchorPresents.has(tick) && plan ? mountReading(anchorPresents.get(tick).authoredSkinPose,plan.gear) : null,
    })),
    scope: 'sealed_asset_clip_5pct_anchor_coverage_only_not_animation_quality_or_gameplay',
  }, null, 2));
  if (!ok) process.exitCode = 1;
} catch (error) {
  console.error(JSON.stringify({ ok: false, issue: error.message }));
  process.exitCode = 1;
}
