// Offline GLB append proof and fixed-time FK; no game, damage or physics.
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync} from 'node:fs';

const [beforePath,afterPath] = process.argv.slice(2);
assert(beforePath && afterPath, 'Usage: node check-approved-thrust.mjs <previous Wayfarer GLB> <appended Wayfarer GLB>');
const sum = (a,b) => a.map((x,i)=>x+b[i]);
const sub = (a,b) => a.map((x,i)=>x-b[i]);
const scale = (a,k) => a.map(x=>x*k);
const dot = (a,b) => a.reduce((s,x,i)=>s+x*b[i],0);
const norm = a => Math.hypot(...a);
const unit = a => scale(a,1/norm(a));
const cross = ([x,y,z],[a,b,c]) => [y*c-z*b,z*a-x*c,x*b-y*a];
const hash = b => createHash('sha256').update(b).digest('hex');
const clipName = 'SwordShieldThrust';

function read(path) {
  const bytes = readFileSync(path);
  assert.equal(bytes.toString('ascii',0,4),'glTF');
  assert.equal(bytes.readUInt32LE(4),2);
  assert.equal(bytes.readUInt32LE(8),bytes.length);
  const end = 20+bytes.readUInt32LE(12);
  assert.equal(bytes.toString('ascii',16,20),'JSON');
  assert.equal(bytes.toString('ascii',end+4,end+7),'BIN');
  const doc = JSON.parse(bytes.toString('utf8',20,end));
  const bin = bytes.subarray(end+8);
  assert.equal(bin.length,bytes.readUInt32LE(end));
  const parent = doc.nodes.map(()=>-1);
  doc.nodes.forEach((n,i)=>(n.children??[]).forEach(c=>{ assert.equal(parent[c],-1); parent[c]=i; }));
  function accessor(i) {
    const acc=doc.accessors[i], v=doc.bufferViews[acc.bufferView], width={SCALAR:1,VEC3:3,VEC4:4}[acc.type];
    assert(width && acc.componentType===5126 && v.buffer===0 && !acc.sparse);
    const start=(v.byteOffset??0)+(acc.byteOffset??0), stride=v.byteStride??width*4;
    return Array.from({length:acc.count},(_,k)=>Array.from({length:width},(_,j)=>bin.readFloatLE(start+k*stride+j*4)));
  }
  function point(name, pose, local=[0,0,0]) {
    let i=doc.nodes.findIndex(n=>n.name===name), p=local;
    assert(i>=0,name);
    while(i>=0) {
      const n=doc.nodes[i];
      if(n.matrix) {
        p=p.map((_,row)=>p.reduce((s,x,col)=>s+x*n.matrix[col*4+row],n.matrix[12+row]));
      } else {
        const t=pose.get(n.name+'.translation')??n.translation??[0,0,0];
        const q=unit(pose.get(n.name+'.rotation')??n.rotation??[0,0,0,1]);
        p=p.map((x,j)=>x*(n.scale?.[j]??1));
        const u=cross(q,p), v=cross(q,u);
        p=sum(t,p.map((x,j)=>x+2*(q[3]*u[j]+v[j])));
      }
      i=parent[i];
    }
    return p;
  }
  function pose(clip,t) {
    return new Map(clip.channels.map(c=>{
      const s=clip.samplers[c.sampler], times=accessor(s.input).flat(), keys=accessor(s.output);
      let i=times.findIndex(x=>x>=t); if(i<0)i=times.length-1;
      const a=Math.max(0,i-1), f=a===i?0:Math.max(0,Math.min(1,(t-times[a])/(times[i]-times[a])));
      let values;
      if(c.target.path==='rotation') {
        const q=unit(keys[a]); let r=unit(keys[i]), cos=dot(q,r);
        if(cos<0){r=scale(r,-1);cos=-cos;}
        if(cos>.9995) values=unit(sum(scale(q,1-f),scale(r,f)));
        else {const angle=Math.acos(Math.min(1,cos)); values=sum(scale(q,Math.sin((1-f)*angle)/Math.sin(angle)),scale(r,Math.sin(f*angle)/Math.sin(angle)));}
      } else values=sum(scale(keys[a],1-f),scale(keys[i],f));
      return [doc.nodes[c.target.node].name+'.'+c.target.path,values];
    }));
  }
  return {bytes,doc,bin,point,pose,accessor};
}

const a=read(beforePath), b=read(afterPath), aDoc=a.doc, bDoc=b.doc;
// The comparator accepts either the original library or a previous revision
// of this one final clip; every unaffected byte remains in the comparison.
function prefix(asset) {
  const {doc,bin}=asset, last=doc.animations.at(-1);
  if(last?.name!==clipName) return {clips:doc.animations,accessors:doc.accessors,views:doc.bufferViews,bin};
  const accessors=[...new Set(last.samplers.flatMap(s=>[s.input,s.output]))].sort((x,y)=>x-y);
  const first=accessors[0], viewFirst=Math.min(...accessors.map(i=>doc.accessors[i].bufferView));
  assert.equal(accessors.length,doc.accessors.length-first,'thrust must own a trailing accessor suffix');
  for(const older of doc.animations.slice(0,-1)) for(const s of older.samplers) assert(s.input<first&&s.output<first);
  const offset=doc.bufferViews[viewFirst].byteOffset;
  return {clips:doc.animations.slice(0,-1),accessors:doc.accessors.slice(0,first),views:doc.bufferViews.slice(0,viewFirst),bin:bin.subarray(0,offset)};
}
const old=prefix(a), current=prefix(b);
assert.deepEqual(current.clips,old.clips,'existing clips changed');
assert.deepEqual(current.accessors,old.accessors,'existing accessors changed');
assert.deepEqual(current.views,old.views,'existing buffer range changed');
assert(old.bin.equals(current.bin),'existing raw binary bytes changed');
for(const key of Object.keys(aDoc).filter(k=>!['animations','accessors','bufferViews','buffers'].includes(k)))
  assert.deepEqual(bDoc[key],aDoc[key],key+' changed');

const clip=bDoc.animations.at(-1), idle=bDoc.animations.find(a=>a.name==='SwordShieldIdle');
assert.equal(clip.name,clipName);
assert.equal(clip.channels.length,21);
const time=b.accessor(clip.samplers[0].input).flat();
assert(time[0]===0 && Math.abs(time.at(-1)-1.08)<1e-6);
const bind=new Map(), gripOrigin=b.point('WeaponGrip',bind);
const toBindLocalY=[0,1,2].map(i=>b.point('WeaponGrip',bind,[0,1,2].map(j=>i===j?1:0))[1]-gripOrigin[1]);
const anchor=b.pose(idle,0);
for(const t of [0,1.08]) {
  const p=b.pose(clip,t);
  for(const name of ['RightHandSocket','WeaponGrip','WeaponTip','ShieldFront','LeftAnkle','RightAnkle'])
    assert(norm(sub(b.point(name,p),b.point(name,anchor)))<=.0001,`${name} endpoint misses idle`);
}
const rows=[];
for(let i=68;i<=94;i++) {
  const t=i*.005, p=b.pose(clip,t);
  const blade=unit(sub(b.point('WeaponGrip',p,toBindLocalY),b.point('WeaponGrip',p)));
  const palm=b.point('RightHandSocket',p), tip=sum(palm,scale(blade,1.27));
  // Policy in Scene::UseSwordPointForThrust: preserve only front 30% of
  // unmodified 1.31 m long visible edge. It is not the guard or whole blade.
  const pointBegin=sub(tip,scale(blade,1.31*.30));
  const left=b.point('LeftAnkle',p),right=b.point('RightAnkle',p);
  if(i===68) assert(tip[2]>=.65 && tip[2]<=.85,'blade point had already passed the near target at startup');
  assert(tip[1]>=.95 && tip[1]<=1.50 && Math.abs(tip[0])<=.31 && tip[2]>=.65 && tip[2]<=1.84,`${t}: chest line ${tip}`);
  assert(Math.abs(blade[0])<=.03 && blade[2]>=Math.cos(33*Math.PI/180),`${t}: point left the attack plane ${blade}`);
  assert(left[0]<right[0],`${t}: crossed ankles`);
  assert(!rows.length || tip[2]>=rows.at(-1).tip[2]-.002,`${t}: point retracts during the delivery`);
  rows.push({t,palm,tip,pointBegin,blade});
}
const envelope=values=>[Math.min(...values),Math.max(...values)];
const closePlane=rows.filter(r=>r.pointBegin[2]<=.68&&r.tip[2]>=.68).map(r=>({t:r.t,
  localY:r.pointBegin[1]+(r.tip[1]-r.pointBegin[1])*(.68-r.pointBegin[2])/(r.tip[2]-r.pointBegin[2])}));
assert(closePlane.length>=3&&closePlane.every(r=>r.localY>=.95&&r.localY<=1.45),'near .68 m plane would miss the chest window');
const extension=rows.find(r=>r.t>=.43&&r.t<=.46&&r.tip[2]>=1.70&&r.blade[2]>=Math.cos(10*Math.PI/180));
assert(extension,'full extension not contained in the effective window');
assert(time.length===131 && time.slice(0,-1).every((t,i)=>Math.abs(t-i/120)<1e-6),'rapid delivery must be baked on exact 120 Hz grid');
console.log(JSON.stringify({clip:clipName,baseline:hash(a.bytes),candidate:hash(b.bytes),originalClips:old.clips.length,
  originalBinaryBytes:old.bin.length,authoredSamples:time.length,activeSamples:rows.length,closePlane,extension,
  tipXYZ:[0,1,2].map(i=>envelope(rows.map(r=>r.tip[i]))),
  palmZ:envelope(rows.map(r=>r.palm[2])),axisDotForward:envelope(rows.map(r=>r.blade[2])),rows},null,2));
