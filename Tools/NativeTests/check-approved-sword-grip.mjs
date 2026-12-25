// Independent, offline GLB byte comparison and signed weapon-axis FK gate.
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';

const args = process.argv.slice(2);
assert.equal(args.length, 2, 'Usage: node check-approved-sword-grip.mjs <old GLB> <new GLB>');
const dot = (a, b) => a.reduce((sum, n, i) => sum + n * b[i], 0);
const sub = (a, b) => a.map((n, i) => n - b[i]);
const cross = ([x, y, z], [a, b, c]) => [y*c-z*b, z*a-x*c, x*b-y*a];
const norm = (a) => Math.hypot(...a);
const unit = (a) => {
  const length = norm(a);
  assert(Number.isFinite(length) && length > 1e-7, 'degenerate vector');
  return a.map(n => n / length);
};
const sha = (bytes) => createHash('sha256').update(bytes).digest('hex');

function glb(path) {
  const bytes = readFileSync(path);
  assert.equal(bytes.toString('ascii', 0, 4), 'glTF', path);
  assert.equal(bytes.readUInt32LE(4), 2, path);
  assert.equal(bytes.readUInt32LE(8), bytes.length, path);
  const jsonEnd = 20 + bytes.readUInt32LE(12);
  assert.equal(bytes.toString('ascii', 16, 20), 'JSON', path);
  assert.equal(bytes.toString('ascii', jsonEnd + 4, jsonEnd + 7), 'BIN', path);
  assert.equal(jsonEnd + 8 + bytes.readUInt32LE(jsonEnd), bytes.length, path);
  const doc = JSON.parse(bytes.toString('utf8', 20, jsonEnd));
  function accessor(i) {
    const a = doc.accessors[i], v = doc.bufferViews[a.bufferView];
    const width = { SCALAR: 1, VEC3: 3, VEC4: 4 }[a.type];
    assert(width && a.componentType === 5126 && !a.sparse && v.buffer === 0, 'expected dense float32 animation track');
    const stride = v.byteStride ?? 4 * width;
    const start = jsonEnd + 8 + (v.byteOffset ?? 0) + (a.byteOffset ?? 0);
    assert(start + (a.count - 1)*stride + width*4 <= bytes.length, 'animation data leaves BIN chunk');
    const raw = Buffer.concat(Array.from({length: a.count}, (_, k) =>
      bytes.subarray(start + k*stride, start + k*stride + width*4)));
    const values = Array.from({length: a.count}, (_, k) => Array.from({length: width}, (_, j) =>
      raw.readFloatLE((k*width+j)*4)));
    return {raw, values, width};
  }
  return {doc, accessor, hash: sha(bytes)};
}

function collect(asset) {
  const clips = new Map();
  for (const clip of asset.doc.animations) {
    assert(!clips.has(clip.name), 'duplicate clip');
    const tracks = new Map();
    for (const channel of clip.channels) {
      const {node, path} = channel.target;
      const name = asset.doc.nodes[node].name;
      const id = `${name}.${path}`;
      assert(!tracks.has(id), `${clip.name}: duplicate ${id}`);
      const sampler = clip.samplers[channel.sampler];
      const time = asset.accessor(sampler.input), data = asset.accessor(sampler.output);
      const interpolation = sampler.interpolation ?? 'LINEAR';
      assert.equal(interpolation, 'LINEAR', id);
      assert.equal(time.width, 1);
      assert.equal(data.values.length, time.values.length);
      assert(time.values.every(([t], i) => Number.isFinite(t) && (!i || t > time.values[i-1][0])));
      assert(data.values.every(row => row.every(Number.isFinite)));
      tracks.set(id, {time, data, interpolation});
    }
    assert(tracks.size > 0, `empty clip ${clip.name}`);
    clips.set(clip.name, tracks);
  }
  return clips;
}

function fk(doc) {
  const names = new Map();
  const parents = doc.nodes.map(() => -1);
  doc.nodes.forEach((node, i) => {
    if (node.name) {
      assert(!names.has(node.name), `non-unique node ${node.name}`);
      names.set(node.name, i);
    }
    for (const child of node.children ?? []) {
      assert(child >= 0 && child < doc.nodes.length && parents[child] === -1 && child !== i, 'non-tree hierarchy');
      parents[child] = i;
    }
  });
  const point = (name, pose, local = [0,0,0]) => {
    assert(names.has(name), name);
    let p = local;
    for (let i = names.get(name), count = 0; i !== -1; i = parents[i]) {
      assert(count++ < doc.nodes.length, 'hierarchy cycle');
      const n = doc.nodes[i];
      if (n.matrix) {
        assert(!pose.has(`${n.name}.translation`) && !pose.has(`${n.name}.rotation`), 'animation targets a matrix node');
        p = p.map((_, row) => p.reduce((v, px, col) => v + px*n.matrix[4*col+row], n.matrix[12+row]));
        continue;
      }
      const t = pose.get(`${n.name}.translation`) ?? n.translation ?? [0,0,0];
      const q = unit(pose.get(`${n.name}.rotation`) ?? n.rotation ?? [0,0,0,1]);
      const s = pose.get(`${n.name}.scale`) ?? n.scale ?? [1,1,1];
      const scaled = p.map((v,j) => v*s[j]);
      const a = cross(q,scaled), b = cross(q,a);
      p = scaled.map((v,j) => v+2*(q[3]*a[j]+b[j])+t[j]);
    }
    return p;
  };
  return (tracks, key) => {
    const pose = new Map([...tracks].map(([id, track]) => [id, track.data.values[key]]));
    const grip = point('WeaponGrip',pose);
    const blade = unit(sub(point('WeaponGrip',pose,[0,1,0]),grip));
    const tip = unit(sub(point('WeaponTip',pose),grip));
    const forearm = unit(sub(point('RightWrist',pose),point('RightElbow',pose)));
    assert(dot(blade,tip) >= .99999, 'canonical +Y and signed WeaponTip disagree');
    return {dot: dot(blade,forearm), blade, forearm};
  };
}

const old = glb(args[0]), candidate = glb(args[1]);
assert.deepEqual(candidate.doc.nodes,old.doc.nodes,'bind transforms / graph changed');
assert.deepEqual(candidate.doc.scenes,old.doc.scenes,'scenes changed');
for (const field of ['scene','skins','meshes','materials','images','textures','samplers']) {
  assert.deepEqual(candidate.doc[field],old.doc[field],`${field} changed`);
}
const before = collect(old), after = collect(candidate);
assert.deepEqual([...after.keys()],[...before.keys()],'animation set/order changed');
const measure = fk(candidate.doc);
let comparedTracks = 0, bowTracks = 0, phase36 = null;
const changed = [];
for (const [name, oldTracks] of before) {
  const newTracks = after.get(name);
  const prototype = oldTracks.values().next().value;
  const allOldTimes = prototype.time.raw;
  for (const [id, a] of oldTracks) {
    const b = newTracks.get(id);
    assert(b, `${name}/${id} was removed`);
    assert.equal(b.interpolation,a.interpolation,`${name}/${id} interpolation changed`);
    assert.equal(b.data.width,a.data.width,`${name}/${id} accessor width changed`);
    assert(b.time.raw.equals(a.time.raw),`${name}/${id} phase or duration changed`);
    assert(b.data.raw.equals(a.data.raw),`${name}/${id} existing values changed`);
    comparedTracks++;
    if (name.startsWith('Bow')) bowTracks++;
  }
  const additions = [...newTracks.keys()].filter(id => !oldTracks.has(id));
  if (!additions.length) continue;
  assert(name.startsWith('SwordShield'), `${name}: non-sword clip changed`);
  assert.deepEqual(additions,['WeaponGrip.rotation'],`${name}: unexpected additional channel`);
  const rotation = newTracks.get(additions[0]);
  assert.equal(rotation.data.width,4,`${name}: not a quaternion track`);
  assert(rotation.time.raw.equals(allOldTimes),`${name}: added track does not use identical key times`);
  assert([...oldTracks.values()].every(t => t.time.raw.equals(allOldTimes)),
    `${name}: old channels have different sample clocks; key-index FK is ambiguous`);
  let minimumDot = 1;
  const rows = rotation.data.values;
  for (let key = 0; key < rows.length; key++) {
    assert(Math.abs(norm(rows[key])-1) <= 1e-5,`${name} key ${key}: non-unit quaternion`);
    assert(!key || dot(rows[key-1],rows[key]) >= 0,`${name} key ${key}: quaternion hemisphere cut`);
    const result = measure(newTracks,key);
    assert(result.dot >= .985,`${name} key ${key}: signed axis outside forearm gate: ${result.dot}`);
    minimumDot = Math.min(minimumDot,result.dot);
    const seconds = rotation.time.values[key][0];
    if (name === 'SwordShieldLight' && Math.abs(seconds-36/60) <= 1e-6) {
      const oldResult = measure(oldTracks,key);
      assert(oldResult.dot < .985,'phase 36 did not reproduce original failure');
      phase36 = {key, seconds, before: oldResult, after: result};
    }
  }
  changed.push({clip:name,keys:rows.length,duration:rotation.time.values.at(-1)[0],minimumDot,
    timeTrackSha256:sha(rotation.time.raw),gripRotationsSha256:sha(rotation.data.raw)});
}
assert(changed.length && phase36 && bowTracks,'requires changed sword tracks, Light phase 36, and unchanged bow controls');
console.log(JSON.stringify({oldSha256:old.hash,newSha256:candidate.hash,comparedTracks,bowTracks,changed,phase36},null,2));
