// Independent GLB byte/animation graph check: no Blender or game runtime.
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync} from 'node:fs';

const root = new URL('../../', import.meta.url);
const folder = new URL('Res/Model/Character/AdventurerBefore/', root);
const receipt = JSON.parse(readFileSync(new URL('combat-motion-receipt.json', folder), 'utf8'));
const pin = (path, hash) => {
  const bytes = readFileSync(new URL(path, root));
  assert.equal(createHash('sha256').update(bytes).digest('hex'), hash, path);
  return bytes;
};

function glb(bytes) {
  const jsonEnd = 20 + bytes.readUInt32LE(12);
  assert.equal(bytes.toString('ascii', 0, 4), 'glTF');
  assert.equal(bytes.readUInt32LE(8), bytes.length);
  const doc = JSON.parse(bytes.toString('utf8', 20, jsonEnd));
  function accessor(i) {
    const a = doc.accessors[i], v = doc.bufferViews[a.bufferView];
    const count = { SCALAR: 1, VEC3: 3, VEC4: 4 }[a.type];
    assert(a.componentType === 5126 && count);
    const start = jsonEnd + 8 + (v.byteOffset ?? 0) + (a.byteOffset ?? 0);
    return Array.from({length: a.count}, (_, k) => Array.from({length: count}, (_, j) =>
      bytes.readFloatLE(start + k * (v.byteStride ?? count * 4) + j * 4)));
  }
  return {doc, accessor};
}

const dot = (a, b) => a.reduce((sum, v, i) => sum + v * b[i], 0);
const degrees = (a, b) => 360 * Math.acos(Math.min(1, Math.abs(dot(a, b)) / (Math.hypot(...a) * Math.hypot(...b)))) / Math.PI;
const sig = (n) => Object.fromEntries(Object.entries(n).filter(([k]) => !['skin','mesh'].includes(k)));
const matrixLocal = (n) => n.matrix ? n.matrix.slice(12, 15) : n.translation ?? [0, 0, 0];

// Offline GLB forward kinematics. Compare direct cuts at authored clip endpoints
// against *all* authored idle key phases, not a guessed runtime idle frame.
const positionDelta = (a, b) => Math.hypot(...a.map((v, i) => v - b[i]));
const cross3 = ([x,y,z], [a,b,c]) => [y*c-z*b, z*a-x*c, x*b-y*a];
function worldPoint(doc, parents, pose, index) {
  let point = [0, 0, 0];
  for (let i = index; i !== -1; i = parents[i]) {
    const {name, translation = [0,0,0], rotation = [0,0,0,1], scale = [1,1,1], matrix} = doc.nodes[i];
    if (matrix) {
      assert(!pose.has(`${name}.translation`) && !pose.has(`${name}.rotation`), 'animated matrix node');
      point = point.map((_, row) => point.reduce((v, p, col) => v + p * matrix[col * 4 + row], matrix[12 + row]));
      continue;
    }
    const t = pose.get(`${name}.translation`) ?? translation;
    const q = pose.get(`${name}.rotation`) ?? rotation;
    const unit = q.map((r) => r / Math.hypot(...q));
    const s = point.map((v, j) => v * scale[j]);
    const a = cross3(unit, s), b = cross3(unit, a);
    point = s.map((v, j) => v + 2 * (unit[3] * a[j] + b[j]) + t[j]);
  }
  return point;
}

function cutMetrics(doc, clipTracks, from, to, socketNames) {
  const parents = doc.nodes.map(() => -1);
  doc.nodes.forEach((n, i) => (n.children ?? []).forEach((child) => {
    assert(parents[child] === -1 && child !== i, 'non-tree node graph');
    parents[child] = i;
  }));
  for (let i = 0; i < parents.length; ++i) {
    const visited = new Set();
    for (let j = i; j !== -1; j = parents[j]) {
      assert(!visited.has(j), 'cycle in node graph');
      visited.add(j);
    }
  }
  const poses = ({clip, key}) => {
    const {tracks, times} = clipTracks.get(clip);
    assert(tracks?.size > 0);
    const count = times.length;
    const indices = key === 'all' ? Array.from({length: count}, (_, i) => i) : [key === 'end' ? count - 1 : 0];
    return indices.map(i => ({seconds: times[i], pose: new Map([...tracks].map(([id, rows]) => [id, rows[i]]))}));
  };
  const samples = [];
  for (const a of poses(from)) for (const b of poses(to)) {
    let peak = {joint: '', deg: 0};
    for (const [id, q] of a.pose) if (id.endsWith('.rotation')) {
      const value = degrees(q, b.pose.get(id));
      if (value > peak.deg) peak = {joint: id.split('.')[0], deg: value};
    }
    const socketM = Object.fromEntries(socketNames.map(name => {
      const index = doc.nodes.findIndex(n => n.name === name);
      assert(index >= 0, name);
      return [name, positionDelta(worldPoint(doc, parents, a.pose, index), worldPoint(doc, parents, b.pose, index))];
    }));
    samples.push({fromSeconds: a.seconds, toSeconds: b.seconds, peak,
      hipsM: positionDelta(a.pose.get('Hips.translation'), b.pose.get('Hips.translation')), socketM});
  }
  const range = values => [Math.min(...values), Math.max(...values)];
  const worst = samples.reduce((max, row) => row.peak.deg > max.peak.deg ? row : max);
  return {from, to, pairs: samples.length, firstPair: samples[0], worstRotationPair: worst,
    peakRotationDegRange: range(samples.map(s => s.peak.deg)), hipsMRange: range(samples.map(s => s.hipsM)),
    socketMRange: Object.fromEntries(socketNames.map(s => [s, range(samples.map(row => row.socketM[s]))]))};
}

const output = [];
for (const [role, report] of Object.entries(receipt.assets)) {
  const {doc: bind} = glb(pin(report.targetPackedModel, report.targetPackedModelSha256));
  const {doc, accessor} = glb(pin(report.asset, report.sha256));
  pin(report.approvedBlend, report.approvedBlendSha256);
  assert.deepEqual(doc.nodes, bind.nodes.map(sig));
  assert.deepEqual(doc.scenes, bind.scenes);
  assert(!doc.skins && !doc.meshes);
  assert.deepEqual(doc.animations.map(a => a.name), Object.keys(report.clips));
  assert.deepEqual(doc.animations.slice(11).map(a => a.name),
    ['SwordShieldHit', 'BowHit', 'SwordShieldDodge', 'SwordShieldLight2', 'BowRun',
      ...(role === 'player-wayfarer' ? ['SwordShieldShove', 'SwordShieldPairReady', 'SwordShieldThrust'] : [])]);
  const jointIds = new Set(bind.skins[0].joints);
  const endPoses = new Map();
  const clipTracks = new Map();
  let channels = 0, keys = 0, moving = 0, maxQ = 0;
  for (const clip of doc.animations) {
    const trace = report.clips[clip.name];
    pin(trace.source, trace.sourceSha256);
    const localPaths = new Map();
    const tracks = new Map();
    let clipTimes;
    const near = (n, target) => Math.abs(n - target) <= 1e-6;
    for (const item of clip.channels) {
      const {node, path} = item.target;
      assert(jointIds.has(node));
      const joint = doc.nodes[node].name;
      const id = `${joint}.${path}`;
      assert(!localPaths.has(id));
      const sampler = clip.samplers[item.sampler];
      assert.equal(sampler.interpolation, 'LINEAR');
      const times = accessor(sampler.input).flat(), rows = accessor(sampler.output);
      assert.equal(times.length, trace.sampleCount);
      assert.equal(rows.length, trace.sampleCount);
      assert(times[0] === 0 && trace.durationSeconds > 0 && near(times.at(-1), trace.durationSeconds));
      assert(times.slice(0, -1).every((t, i) => near(t, i / (trace.sampleRateHz ?? receipt.sampleRateHz)) && t < times[i + 1]));
      if (clipTimes) assert.deepEqual(times, clipTimes, `unequal channel clocks in ${clip.name}`);
      else clipTimes = times;
      if (path === 'translation') {
        assert.equal(joint, 'Hips');
        const t = matrixLocal(doc.nodes[node]);
        for (const row of rows) assert(near(row[0], t[0]) && near(row[2], t[2]), 'unexpected root-model XZ travel');
      } else {
        assert.equal(path, 'rotation');
        for (let i = 0; i < rows.length; i++) {
          maxQ = Math.max(maxQ, Math.abs(dot(rows[i], rows[i]) - 1));
          assert(i === 0 || dot(rows[i - 1], rows[i]) >= 0, 'quaternion hemisphere changed');
        }
        if (rows.some(q => degrees(q, rows[0]) > 1)) moving++;
      }
      channels++;
      keys += rows.length;
      localPaths.set(id, [rows[0], rows.at(-1)]);
      tracks.set(id, rows);
    }
    const swordGrip = role === 'player-wayfarer' && clip.name.startsWith('SwordShield');
    assert.equal(Boolean(trace.swordGrip), swordGrip, `sword grip receipt scope: ${role}/${clip.name}`);
    assert.equal(localPaths.has('WeaponGrip.rotation'), swordGrip, `sword grip channel scope: ${role}/${clip.name}`);
    assert.equal(trace.targetRotations, swordGrip ? 20 : 19);
    assert.equal(localPaths.size, trace.targetRotations + 1); // rotations and the original Hips translation
    endPoses.set(clip.name, localPaths);
    clipTracks.set(clip.name, {tracks, times: clipTimes});
  }
  assert(maxQ <= 1e-5 && moving > 86);
  const draw = endPoses.get('BowDraw'), recoil = endPoses.get('BowRelease');
  const cross = Math.max(...[...draw.keys()].filter(x => x.endsWith('.rotation'))
    .map(x => degrees(draw.get(x)[1], recoil.get(x)[0])));
  const drawHips = draw.get('Hips.translation')[1], recoilHips = recoil.get('Hips.translation')[0];
  const crossHips = Math.hypot(...drawHips.map((v, i) => v - recoilHips[i]));
  assert(cross < .05, 'approved draw-to-recoil rotation seam');
  const metrics = (from, fromKey, to, toKey, sockets) => cutMetrics(
    doc, clipTracks, {clip: from, key: fromKey}, {clip: to, key: toKey}, sockets);
  const swordSockets = ['WeaponGrip', 'WeaponTip', 'ShieldGrip', 'ShieldFront'];
  const bowSockets = ['LeftHandSocket', 'RightHandSocket'];
  const directCutMetrics = role === 'player-wayfarer' ? [
    metrics('SwordShieldIdle', 'all', 'SwordShieldHeavy', 'start', swordSockets),
    metrics('SwordShieldHeavy', 'end', 'SwordShieldIdle', 'all', swordSockets),
    metrics('SwordShieldThrust', 'end', 'SwordShieldIdle', 'start', swordSockets),
  ] : [
    metrics('BowIdle', 'all', 'BowDraw', 'start', bowSockets),
    metrics('BowDraw', 'end', 'BowRelease', 'start', bowSockets),
    metrics('BowRelease', 'end', 'BowIdle', 'all', bowSockets),
  ];
  if (role === 'nia-rainpaw')
    assert(Object.values(directCutMetrics[1].firstPair.socketM).every(d => d < .001), 'draw-to-release hands drift by >=1 mm');
  output.push({role, motionSha256: report.sha256, skinSha256: report.targetPackedModelSha256,
               clips: doc.animations.length, matchingNodeGraph: true, channels, keys, movingChannels: moving,
               maxQuaternionLengthSquaredError: maxQ, drawToRecoilMaxLocalJointDiscontinuityDeg: cross,
               drawToRecoilHipTranslationDiscontinuityM: crossHips, directCutMetrics});
}
process.stdout.write(`${JSON.stringify(output, null, 2)}\n`);
