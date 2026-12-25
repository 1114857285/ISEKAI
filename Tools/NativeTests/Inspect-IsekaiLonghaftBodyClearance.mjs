// Re-skin the actual approved Wayfarer shirt, hips and jacket at sealed native
// Animation Test anchors. This inspects presentation, not collision or HP.
import assert from 'node:assert/strict';
import { createReadStream, readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { dirname, isAbsolute, relative, resolve, sep } from 'node:path';
import { createInterface } from 'node:readline';
import { fileURLToPath } from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '../..');
const argv = process.argv.slice(2), requireClearance = argv.includes('--require-clearance');
const againstIndex = argv.indexOf('--protect-active');
const baselinePath = againstIndex === -1 ? null : argv.splice(againstIndex, 2)[1];
assert(againstIndex === -1 || (baselinePath && !baselinePath.startsWith('--')), '--protect-active requires a prior report');
const dirs = argv.filter(a => a !== '--require-clearance');
assert(dirs.length && dirs.every(a => !a.startsWith('--')),
  'Usage: node Tools/NativeTests/Inspect-IsekaiLonghaftBodyClearance.mjs <audit-folder> [...] [--require-clearance] [--protect-active <prior-json>]');

function projectPath(...paths) {
  const p = resolve(root, ...paths), rel = relative(root, p);
  assert(rel && !isAbsolute(rel) && rel !== '..' && !rel.startsWith('..' + sep),
    'Expected a path inside the project: ' + p);
  return p;
}
const json = p => JSON.parse(readFileSync(p, 'utf8').replace(/^\uFEFF/, ''));
const sha = b => createHash('sha256').update(b).digest('hex');
const clipModel = 'Res/Model/Character/AdventurerBefore/player-wayfarer.glb';

function glb(name) {
  const data = readFileSync(projectPath(name));
  assert.equal(data.readUInt32LE(0), 0x46546c67);
  assert.equal(data.readUInt32LE(4), 2);
  assert.equal(data.readUInt32LE(8), data.length);
  const end = 20 + data.readUInt32LE(12);
  const doc = JSON.parse(data.subarray(20, end)), bin = data.subarray(end + 8);
  const types = { SCALAR: 1, VEC3: 3, VEC4: 4, MAT4: 16 };
  const bytes = { 5121: 1, 5123: 2, 5125: 4, 5126: 4 };
  const reads = { 5121: 'readUInt8', 5123: 'readUInt16LE', 5125: 'readUInt32LE', 5126: 'readFloatLE' };
  function get(i) {
    const a = doc.accessors[i], v = doc.bufferViews[a.bufferView];
    assert(!a.sparse && v.buffer === 0 && types[a.type] && reads[a.componentType]);
    const n = types[a.type], size = bytes[a.componentType], stride = v.byteStride ?? n * size;
    const offset = (a.byteOffset ?? 0) + (v.byteOffset ?? 0);
    return Array.from({ length: a.count }, (_, row) => Array.from({ length: n }, (_, col) => {
      const raw = bin[reads[a.componentType]](offset + row * stride + col * size);
      return a.normalized && a.componentType !== 5126 ? raw / (2 ** (8 * size) - 1) : raw;
    }));
  }
  return { doc, get, sha256: sha(data) };
}

const model = glb(clipModel), skin = model.doc.skins[0];
assert.equal(model.doc.skins.length, 1);
const binds = model.get(skin.inverseBindMatrices);
const bones = skin.joints.map(i => model.doc.nodes[i].name);
const parent = new Map(model.doc.nodes.flatMap(n => (n.children ?? []).map(i => [model.doc.nodes[i], n])));
const parts = model.doc.nodes.filter(n => /^player\.(?:body\.(?:shirt|hips)$|jacket\.)/.test(n.name))
  .map(n => {
    // This asset's skinned mesh nodes and their root are identity: no SourceMeshLocal bind transform.
    for (let node = n; node; node = parent.get(node)) {
      assert(!node.matrix && !node.translation && !node.scale && !node.rotation, node.name);
    }
    assert.equal(n.skin, 0);
    return {
      name: n.name,
      closed: n.name.startsWith('player.body.'),
      meshes: model.doc.meshes[n.mesh].primitives.map(p => {
        assert.equal(p.mode ?? 4, 4);
        const points = model.get(p.attributes.POSITION), joints = model.get(p.attributes.JOINTS_0);
        const weights = model.get(p.attributes.WEIGHTS_0), indices = model.get(p.indices).flat();
        assert(points.length === joints.length && points.length === weights.length && indices.length % 3 === 0);
        return {
          vertices: points.map((v, i) => weights[i].flatMap((w, k) => {
            const joint = joints[i][k];
            return w ? [{ w, name: bones[joint], pos: transform(v, binds[joint]) }] : [];
          })),
          indices,
        };
      }),
    };
  });
assert.equal(parts.filter(p => p.closed).length, 2);
assert.equal(parts.filter(p => !p.closed).length, 5);

const spec = {
  // Match the real authored rigid parts (CharacterLonghaftWeapons.h), not socket marker endpoints.
  Spear: { minY: -.828, maxY: 1.230, gripRear: -.32, gripLead: .14,
    windows: { SpearJab: [.20, .32], SpearAdvance: [.32, .47] } },
  Staff: { minY: -.704, maxY: .89428971, gripRear: -.08, gripLead: .17,
    windows: { StaffBolt: [.22, .26], StaffScreen: [.72, .76] } },
};

function transform([x, y, z], m) {
  return [m[0] * x + m[4] * y + m[8] * z + m[12],
    m[1] * x + m[5] * y + m[9] * z + m[13],
    m[2] * x + m[6] * y + m[10] * z + m[14]];
}
const add = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const mul = (a, n) => [a[0] * n, a[1] * n, a[2] * n];
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const length = a => Math.hypot(...a);

function rayTriangle(origin, d, a, b, c) {
  const u = sub(b, a), v = sub(c, a), k = cross(d, v), det = dot(u, k);
  if (Math.abs(det) < 1.e-10) return null;
  const o = sub(origin, a), x = dot(o, k) / det;
  if (x < -1.e-8 || x > 1 + 1.e-8) return null;
  const h = cross(o, u), y = dot(d, h) / det;
  if (y < -1.e-8 || x + y > 1 + 1.e-8) return null;
  return dot(v, h) / det;
}

function skinParts(joints, actor) {
  return parts.map(part => {
    const tris = [];
    for (const p of part.meshes) {
      const positions = p.vertices.map(v => transform(v.reduce((acc, { w, name, pos }) =>
        add(acc, mul(transform(pos, joints[name]), w)), [0, 0, 0]), actor));
      for (let i = 0; i < p.indices.length; i += 3)
        tris.push([positions[p.indices[i]], positions[p.indices[i + 1]], positions[p.indices[i + 2]]]);
    }
    return { name: part.name, closed: part.closed, tris };
  });
}

function crossings(p, d, triangles, end = Infinity) {
  const all = [];
  for (const tri of triangles) {
    const t = rayTriangle(p, d, ...tri);
    if (t !== null && t > 1.e-7 && t < end - 1.e-7 && !all.some(a => Math.abs(a - t) < 1.e-6)) all.push(t);
  }
  return all.sort((a, b) => a - b);
}
function classifiedInside(p, triangles) {
  // Majority of independent rays: duplicate hits on a triangulation seam are deduplicated.
  // Only applies to the closed body meshes, never to individual tailored jacket parts.
  return [[1, .0992, .1525], [.0436, 1, -.1313], [-.1211, .0711, 1]].filter(
    d => crossings(p, d, triangles).length % 2).length >= 2;
}

function inspect(row, anchor, family) {
  const p = row.authoredSkinPose, joints = p?.submittedJointMatrices, actor = p?.rootMatrix;
  assert(p?.space === 'target_gltf_model_meters' && p.rigId === 'isekai-gltf-wayfarer');
  assert(actor.length === 16 && actor.every(Number.isFinite));
  for (const bone of bones) assert(joints[bone]?.length === 16 && joints[bone].every(Number.isFinite), bone);
  const shaft = p.equipmentWorldMatrices.find(part => part.partId === 700)?.world;
  assert(shaft?.length === 16 && shaft.every(Number.isFinite), 'Missing true submitted longhaft');
  const rigid = spec[family], bounds = rigid.windows[row.clipId];
  const modelPos = name => joints[name].slice(12, 15);
  const wp = name => transform(modelPos(name), actor);
  const rigidAt = y => transform([0, y, 0], shaft);
  const start = rigidAt(rigid.minY), end = rigidAt(rigid.maxY);
  const shafts = [], arms = {};
  const shell = skinParts(joints, actor);
  for (const part of shell) {
    const hits = crossings(start, sub(end, start), part.tris, 1);
    if (hits.length) shafts.push({ mesh: part.name, yMeters: hits.map(t => rigid.minY + (rigid.maxY - rigid.minY) * t) });
  }
  for (const [side, grip] of [['Left', rigid.gripLead], ['Right', rigid.gripRear]]) {
    const elbow = wp(side + 'Elbow'), wrist = wp(side + 'Wrist'), palm = wp(side + 'HandSocket');
    const insideBody = [], forearmCrosses = [], wristToPalmCrosses = [];
    for (const part of shell) {
      if (part.closed && classifiedInside(palm, part.tris)) insideBody.push(part.name);
      if (crossings(elbow, sub(wrist, elbow), part.tris, 1).length) forearmCrosses.push(part.name);
      if (crossings(wrist, sub(palm, wrist), part.tris, 1).length) wristToPalmCrosses.push(part.name);
    }
    arms[side] = { shoulderModelMeters: modelPos(side + 'Shoulder'), elbowModelMeters: modelPos(side + 'Elbow'),
      wristModelMeters: modelPos(side + 'Wrist'), palmModelMeters: modelPos(side + 'HandSocket'),
      palmToGripMeters: length(sub(palm, rigidAt(grip))), insideBody, forearmCrosses, wristToPalmCrosses };
  }
  return {
    frameId: row.frameId, capturedFrameId: anchor.cleanImage?.frameId ?? null, tick: row.tick, epoch: row.epoch,
    sourceSeconds: row.clipSampleTime, percent: anchor.targets.map(t => t.percent),
    inNominalEventWindow: bounds ? row.clipSampleTime >= bounds[0] - 1.e-6 && row.clipSampleTime <= bounds[1] + 1.e-6 : false,
    hipsModelMeters: modelPos('Hips'), spineModelMeters: modelPos('Spine'), chestModelMeters: modelPos('Chest'),
    shaftWorldMeters: { start, end }, shaftWorldMatrix: shaft, shaftCrosses: shafts, arms,
    clearancePass: shafts.length === 0 && Object.values(arms).every(a => !a.insideBody.length &&
      !a.forearmCrosses.length && !a.wristToPalmCrosses.length),
  };
}

const runs = new Map(), cases = [];
for (const arg of dirs) {
  const dir = projectPath(arg);
  for (const e of json(projectPath(dir, 'progress.json'))) {
    const family = e.clip.startsWith('Spear') ? 'Spear' : e.clip.startsWith('Staff') ? 'Staff' : null;
    if (!family || e.state !== 'verified_pose') continue;
    const report = json(projectPath(dir, e.id + '.review.json')), runDir = projectPath(e.run);
    assert(report.ok && report.poseCoverageComplete && report.rigId === 'isekai-gltf-wayfarer' && report.epoch === e.epoch);
    assert.equal(report.caseId, e.id);
    assert.equal(report.clip, e.clip);
    const out = { caseId: e.id, clip: e.clip, family, buildSha256: report.buildSha256,
      runDirectory: relative(root, runDir), traceSha256: null, rows: [] };
    cases.push(out);
    if (!runs.has(runDir)) runs.set(runDir, new Map());
    const requests = runs.get(runDir);
    for (const anchor of report.anchors) {
      const frame = anchor.poseFrameId;
      assert(Number.isInteger(frame) && !requests.has(frame));
      requests.set(frame, { anchor, out, family, epoch: e.epoch });
    }
  }
}
assert(cases.length, 'No verified, sealed Wayfarer longhaft case in the supplied audit folders');
for (const [runDir, requests] of runs) {
  const seal = json(projectPath(runDir, 'animation-test.run.json'));
  assert(seal.cleanup.processGone && seal.cleanup.sessionClosed && seal.cleanup.protectedFilesUnchanged &&
    seal.cleanup.temporaryEntityCount === 0);
  for (const { out } of requests.values()) {
    assert.equal(seal.buildSha256, out.buildSha256);
    out.traceSha256 = seal.trace.sha256;
  }
  const stream = createReadStream(projectPath(runDir, seal.trace.path)), hash = createHash('sha256');
  stream.on('data', b => hash.update(b));
  for await (const line of createInterface({ input: stream, crlfDelay: Infinity })) {
    if (!line.startsWith('{"kind":"present",')) continue;
    const frame = /"frameId":(\d+),/.exec(line);
    const req = frame ? requests.get(Number(frame[1])) : null;
    if (!req) continue;
    const row = JSON.parse(line);
    assert(row.clean && row.sessionId === seal.sessionId && row.epoch === req.epoch &&
      row.tick === req.anchor.tick && row.clipId === req.out.clip &&
      Math.abs(req.anchor.sourceSeconds - row.clipSampleTime) < 2.e-6, req.out.caseId);
    req.out.rows.push(inspect(row, req.anchor, req.family));
    requests.delete(Number(frame[1]));
  }
  assert.equal(hash.digest('hex'), seal.trace.sha256, 'Original sealed native trace digest changed');
  assert.equal(requests.size, 0, 'Anchor missing from original trace');
}
for (const c of cases) {
  c.rowCount = c.rows.length;
  c.shaftCrossingRows = c.rows.filter(r => r.shaftCrosses.length).length;
  c.palmInsideRows = c.rows.filter(r => Object.values(r.arms).some(a => a.insideBody.length)).length;
  c.eventFailedRows = c.rows.filter(r => r.inNominalEventWindow && !r.clearancePass).length;
  c.failedRows = c.rows.filter(r => !r.clearancePass).length;
}
const clearancePass = cases.every(c => c.failedRows === 0);
let protectedPresentations = null;
if (baselinePath) {
  const prior = json(projectPath(baselinePath));
  assert.equal(prior.modelSha256, model.sha256, 'Baseline model does not match');
  const guard = 2 / 60;
  protectedPresentations = cases.filter(c => ['SpearJab','SpearAdvance','StaffBolt'].includes(c.clip)).map(c => {
    const old = prior.cases.filter(b => b.caseId === c.caseId);
    assert.equal(old.length, 1, c.caseId + ': expected one baseline case');
    const original = new Map(old[0].rows.map(row => [row.tick,row]));
    const [start,end] = spec[c.family].windows[c.clip];
    const anchors = c.rows.filter(row => row.sourceSeconds >= start - guard + 2.e-6 &&
      row.sourceSeconds <= end + guard - 2.e-6).map(row => {
      const before = original.get(row.tick);
      assert(before && Math.abs(row.sourceSeconds - before.sourceSeconds) < 2.e-6, c.caseId + ': baseline phase mismatch');
      assert.equal(before.shaftWorldMatrix.length, 16, c.caseId + ': baseline weapon frame missing');
      return { tick: row.tick, sourceSeconds: row.sourceSeconds,
        greatestMatrixElementDelta: Math.max(...row.shaftWorldMatrix.map((x, i) => Math.abs(x - before.shaftWorldMatrix[i]))) };
    });
    assert(anchors.length, c.caseId + ': protected samples missing');
    return { caseId: c.caseId, exact: anchors.every(r => r.greatestMatrixElementDelta === 0), anchors };
  });
  assert(protectedPresentations.length, 'No spear or bolt case to compare');
}
console.log(JSON.stringify({ scope: 'sealed_wayfarer_centrelines_against_actual_skinned_torso_not_full_limb_mesh_or_combat',
  modelPath: clipModel, modelSha256: model.sha256, clearancePass, protectedPresentations, cases }, null, 2));
if ((requireClearance && !clearancePass) || protectedPresentations?.some(c => !c.exact)) process.exitCode = 1;
