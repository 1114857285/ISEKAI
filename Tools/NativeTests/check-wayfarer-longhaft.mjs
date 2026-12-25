// Read-only asset/FK audit. No simulation, engine process, or damage claim.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';

const [source, candidate] = process.argv.slice(2);
assert(source && candidate, 'Usage: node check-wayfarer-longhaft.mjs <approved motion GLB> <longhaft GLB>');
const sub = (a,b) => a.map((x,i) => x-b[i]);
const sum = (a,b) => a.map((x,i) => x+b[i]);
const len = a => Math.hypot(...a);
const dot = (a,b) => a.reduce((s,x,i) => s+x*b[i],0);
const mul = (a,f) => a.map(x => x*f);
const unit = a => mul(a,1/len(a));
const mix = (a,b,f) => sum(mul(a,1-f),mul(b,f));
const cross = ([x,y,z],[a,b,c]) => [y*c-z*b,z*a-x*c,x*b-y*a];

function glb(path) {
  const b = readFileSync(path), end = 20 + b.readUInt32LE(12);
  assert.equal(b.toString('ascii',0,4),'glTF'); assert.equal(b.readUInt32LE(4),2);
  assert.equal(b.length,b.readUInt32LE(8)); assert.equal(b.toString('ascii',end+4,end+7),'BIN');
  const j = JSON.parse(b.toString('utf8',20,end)), payload = b.subarray(end+8);
  assert.equal(payload.length,b.readUInt32LE(end));
  const rows = i => {
    const a = j.accessors[i], v = j.bufferViews[a.bufferView];
    const w = {SCALAR:1,VEC3:3,VEC4:4}[a.type];
    assert(w && a.componentType === 5126 && v.buffer === 0 && !a.sparse);
    const start = (v.byteOffset ?? 0)+(a.byteOffset ?? 0);
    const stride = v.byteStride ?? w*4;
    return Array.from({length:a.count},(_,k) => Array.from({length:w},(_,d) => payload.readFloatLE(start+k*stride+d*4)));
  };
  return {j,rows,sha:createHash('sha256').update(b).digest('hex')};
}

const {j} = glb(source), p = glb(candidate);
assert.deepEqual(p.j.nodes,j.nodes,'candidate changed rest bones or hierarchy');
assert.deepEqual(p.j.scenes,j.scenes);
const parents = j.nodes.map(() => -1);
j.nodes.forEach((n,i) => (n.children ?? []).forEach(c => {assert.equal(parents[c],-1); parents[c]=i;}));
function transformPoint(node, pose, value=[0,0,0]) {
  for (let id = node; id >= 0; id = parents[id]) {
    const n = j.nodes[id];
    if (n.matrix) {
      value = value.map((_,r) => value.reduce((s,x,c) => s+x*n.matrix[c*4+r],n.matrix[12+r]));
    } else {
      const q = unit(pose.get(`${id}/rotation`) ?? n.rotation ?? [0,0,0,1]);
      const v = value.map((x,a) => x*(n.scale?.[a] ?? 1));
      const u = cross(q,v), w = cross(q,u);
      value = sum(pose.get(`${id}/translation`) ?? n.translation ?? [0,0,0], sum(v,mul(sum(mul(u,q[3]),w),2)));
    }
  }
  return value;
}
function quaternion(a,b,t) {
  let d = dot(a,b);
  if(d<0){b=mul(b,-1);d=-d;}
  if(d>.9995)return unit(mix(a,b,t));
  const s=Math.acos(Math.min(1,d));
  return unit(sum(mul(a,Math.sin((1-t)*s)/Math.sin(s)),mul(b,Math.sin(t*s)/Math.sin(s))));
}

const right=j.nodes.findIndex(n=>n.name==='RightHandSocket');
const left=j.nodes.findIndex(n=>n.name==='LeftHandSocket');
assert(right>=0 && left>=0);
const used = ['Spear','Staff'].flatMap(n => ['Idle','Walk','Run','Hit','Dodge'].map(v=>n+v))
  .concat(['SpearJab','SpearAdvance','StaffBolt','StaffScreen']);
assert.deepEqual(p.j.animations.map(a=>a.name).sort(), used.sort());
const active = {SpearJab:[.20,.32], SpearAdvance:[.32,.47]};
const proof=[];
for(const c of p.j.animations){
  const spear=c.name.startsWith('Spear');
  const track=c.channels.map(ch=>{
    const sa=c.samplers[ch.sampler], time=p.rows(sa.input).flat(), frames=p.rows(sa.output);
    assert.equal(time.length,frames.length);assert(time.every((t,i)=>i===0?t===0:t>time[i-1]));
    assert.equal(sa.interpolation,'LINEAR');
    const rotation=ch.target.path==='rotation';
    assert(rotation || (ch.target.path==='translation' && j.nodes[ch.target.node].name==='Hips'));
    assert(frames.every(v=>v.every(Number.isFinite) && (!rotation || Math.abs(1-len(v))<1e-5)));
    return {key:`${ch.target.node}/${ch.target.path}`,time,frames,rotation};
  });
  const duration=track[0].time.at(-1), intervals=Math.ceil(duration/.005);
  let maxLeadGap=0,minTipZ=Infinity,maxTipZ=-Infinity,minBladeBaseZ=Infinity;
  for(let n=0;n<=intervals;n++){
    const t=Math.min(n*.005,duration);
    const pose=new Map(track.map(({key,time,frames,rotation})=>{
      let h=time.findIndex(x=>x>=t); if(h<0)h=time.length-1;
      const l=Math.max(0,h-1), f=l===h?0:(t-time[l])/(time[h]-time[l]);
      return [key,rotation?quaternion(frames[l],frames[h],f):mix(frames[l],frames[h],f)];
    }));
    const rear=transformPoint(right,pose), lead=transformPoint(left,pose), d=sub(lead,rear);
    maxLeadGap=Math.max(maxLeadGap,Math.abs(len(d)-(spear?.46:.25)));
    const gate=active[c.name];
    if(gate && t>=gate[0]-1e-6 && t<=gate[1]+1e-6){
      const tip=sum(rear,mul(unit(d),1.23+.32)), bladeBase=sum(rear,mul(unit(d),.837+.32));
      assert(len(d)>.2 && tip.every(Number.isFinite));
      assert(Math.abs(tip[0])<=.45 && tip[1]>.78 && tip[1]<1.60 && unit(d)[2]>=.85, `${c.name}: wrong active trajectory at ${t}`);
      minBladeBaseZ=Math.min(minBladeBaseZ,bladeBase[2]);
      minTipZ=Math.min(minTipZ,tip[2]);maxTipZ=Math.max(maxTipZ,tip[2]);
    }
  }
  assert(maxLeadGap<.05,`${c.name}: unstable front grip (${maxLeadGap} m)`);
  if(active[c.name]) assert(minBladeBaseZ>.65 && maxTipZ>1.4,`${c.name}: edge lost inside the shaft or beyond actor`);
  proof.push({clip:c.name,intervals,maxLeadGap,minTipZ:Number.isFinite(minTipZ)?minTipZ:null,
    maxTipZ:Number.isFinite(maxTipZ)?maxTipZ:null,minBladeBaseZ:Number.isFinite(minBladeBaseZ)?minBladeBaseZ:null});
}
console.log(JSON.stringify({status:'offline_rig_and_attachment_pass',source:glb(source).sha,candidate:p.sha,proof},null,2));
