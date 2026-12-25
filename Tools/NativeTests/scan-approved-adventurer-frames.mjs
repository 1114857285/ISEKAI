// Offline authored-key FK and CPU skin audit. No imports from game/Blender.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';

const project = new URL('../../', import.meta.url);
const directory = new URL('Res/Model/Character/AdventurerBefore/', project);
const detail = process.argv.includes('--all');
assert(process.argv.slice(2).every(a => a === '--all'), 'Usage: node scan-approved-adventurer-frames.mjs [--all]');
const receipt = JSON.parse(readFileSync(new URL('combat-motion-receipt.json', directory)));
const limits = Object.freeze({
  determinantError: .002, bindMeshErrorM: .001, jointLengthM: .001, adjacentLocalDeg60Hz: 18,
  rootHorizontalM: .01, hipsAdjacentM60Hz: .035, footGroundM: .035, meshExtentM: 2.5,
  swordForearmDot: .985, guardForwardDot: .85, bowLimbAimAbsDot: .7,
  weaponHandleGapM: .06, bindWeightSum: .001,
});
const kinematics = {rightArm:['RightShoulder','RightElbow','RightWrist'],
  leftArm:['LeftShoulder','LeftElbow','LeftWrist'], rightLeg:['RightHip','RightKnee','RightAnkle'],
  leftLeg:['LeftHip','LeftKnee','LeftAnkle']};
const dot = (a,b) => a.reduce((s,x,i)=>s+x*b[i],0);
const sum = (a,b) => a.map((x,i)=>x+b[i]);
const sub = (a,b) => a.map((x,i)=>x-b[i]);
const mul = (a,k) => a.map(x=>x*k);
const len = a => Math.hypot(...a);
const unit = a => len(a)>1e-8 ? mul(a,1/len(a)) : [NaN,NaN,NaN];
const angle = (a,b) => Math.acos(Math.max(-1,Math.min(1,dot(unit(a),unit(b)))))*180/Math.PI;
const normq = q => mul(q,1/len(q));
const sha = b => createHash('sha256').update(b).digest('hex');
const position = m => m.slice(12,15);
const transform = (m,p) => [0,1,2].map(r=>m[r]*p[0]+m[4+r]*p[1]+m[8+r]*p[2]+m[12+r]);
const identity = [1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1];
const mult = (a,b) => Array.from({length:16},(_,i)=>{
  const c=i&12,r=i&3;
  return a[r]*b[c]+a[4+r]*b[c+1]+a[8+r]*b[c+2]+a[12+r]*b[c+3];
});
const det = m => m[0]*(m[5]*m[10]-m[6]*m[9])-m[4]*(m[1]*m[10]-m[2]*m[9])+m[8]*(m[1]*m[6]-m[2]*m[5]);
function trs(t,[x,y,z,w],s) {
  return [(1-2*(y*y+z*z))*s[0],2*(x*y+z*w)*s[0],2*(x*z-y*w)*s[0],0,
    2*(x*y-z*w)*s[1],(1-2*(x*x+z*z))*s[1],2*(y*z+x*w)*s[1],0,
    2*(x*z+y*w)*s[2],2*(y*z-x*w)*s[2],(1-2*(x*x+y*y))*s[2],0,...t,1];
}

function load(path, pin) {
  const bytes=readFileSync(new URL(path,project)), hash=sha(bytes);
  assert.equal(hash,pin,`asset receipt hash mismatch: ${path}`);
  assert.equal(bytes.toString('ascii',0,4),'glTF');
  assert.equal(bytes.readUInt32LE(4),2);
  assert.equal(bytes.readUInt32LE(8),bytes.length);
  const j=20+bytes.readUInt32LE(12);
  const doc=JSON.parse(bytes.toString('utf8',20,j));
  const data=bytes.subarray(j+8);
  const cache=new Map();
  const codec={
    5120:[1,'readInt8',127],5121:[1,'readUInt8',255],
    5122:[2,'readInt16LE',32767],5123:[2,'readUInt16LE',65535],
    5125:[4,'readUInt32LE',4294967295],5126:[4,'readFloatLE',1],
  };
  function accessor(i) {
    if(cache.has(i)) return cache.get(i);
    const a=doc.accessors[i], v=doc.bufferViews[a.bufferView];
    const n={SCALAR:1,VEC2:2,VEC3:3,VEC4:4,MAT4:16}[a.type];
    const [chunk,read,max]=codec[a.componentType];
    assert(n && !a.sparse && v.buffer===0);
    const stride=v.byteStride??n*chunk, offset=(a.byteOffset??0)+(v.byteOffset??0);
    assert(offset+(a.count-1)*stride+n*chunk<=data.length);
    const values=Array.from({length:a.count},(_,k)=>Array.from({length:n},(_,c)=>{
      const raw=data[read](offset+k*stride+c*chunk);
      return a.normalized ? Math.max(-1,raw/max) : raw;
    }));
    cache.set(i,values);
    return values;
  }
  return { doc, accessor, hash };
}

function worldPose(nodes,parents,tracks,key,alpha=0) {
  const out=[];
  function get(i) {
    if(out[i])return out[i];
    const n=nodes[i], sample=path=>{
      const rows=tracks.get(i)?.get(path)?.values,a=rows?.[key];
      if(!a || !alpha)return a;
      let b=rows[key+1];
      if(path!=='rotation')return a.map((v,j)=>v+(b[j]-v)*alpha);
      let d=dot(normq(a),normq(b));
      if(d<0){b=mul(b,-1);d=-d;}
      if(d>.9995)return normq(a.map((v,j)=>v+(b[j]-v)*alpha));
      const t=Math.acos(Math.min(1,d)), inv=1/Math.sin(t);
      return normq(sum(mul(a,Math.sin((1-alpha)*t)*inv),mul(b,Math.sin(alpha*t)*inv)));
    };
    const local=n.matrix??trs(sample('translation')??n.translation??[0,0,0],
      normq(sample('rotation')??n.rotation??[0,0,0,1]),sample('scale')??n.scale??[1,1,1]);
    return out[i]=parents[i]<0 ? local:mult(get(parents[i]),local);
  }
  return nodes.map((_,i)=>get(i));
}

function skinned(meshVertices,palette,bind=false) {
  const min=[Infinity,Infinity,Infinity], max=[-Infinity,-Infinity,-Infinity];
  const feet=[Infinity,Infinity];
  let maxBindError=0, nonfinite=0;
  for(const {p,j,w,foot} of meshVertices){
    let x=0,y=0,z=0;
    for(let i=0;i<4;i++) if(w[i]){
      const m=palette[j[i]], weight=w[i];
      x+=weight*(m[0]*p[0]+m[4]*p[1]+m[8]*p[2]+m[12]);
      y+=weight*(m[1]*p[0]+m[5]*p[1]+m[9]*p[2]+m[13]);
      z+=weight*(m[2]*p[0]+m[6]*p[1]+m[10]*p[2]+m[14]);
    }
    if(!Number.isFinite(x+y+z)){nonfinite++;continue;}
    min[0]=Math.min(min[0],x); min[1]=Math.min(min[1],y); min[2]=Math.min(min[2],z);
    max[0]=Math.max(max[0],x); max[1]=Math.max(max[1],y); max[2]=Math.max(max[2],z);
    if(foot>=0)feet[foot]=Math.min(feet[foot],y);
    if(bind)maxBindError=Math.max(maxBindError,Math.hypot(x-p[0],y-p[1],z-p[2]));
  }
  return {min,max,feet,maxBindError,nonfinite};
}

function actor(role, reported) {
  const bind=load(reported.targetPackedModel,reported.targetPackedModelSha256), motion=load(reported.asset,reported.sha256);
  const nodes=motion.doc.nodes, ids=Object.fromEntries(nodes.map((n,i)=>[n.name,i]));
  assert.equal(Object.keys(ids).length,nodes.length,'duplicate node name');
  assert.deepEqual(nodes,bind.doc.nodes.map(({skin,mesh,...n})=>n),'animated hierarchy diverges from approved bind');
  const parents=nodes.map(()=>-1);
  for(let i=0;i<nodes.length;i++) for(const child of nodes[i].children??[]){
    assert(child!==i && parents[child]===-1);parents[child]=i;
  }
  for(let i=0;i<nodes.length;i++){let j=i,hops=0;while(j>=0){assert(hops++<nodes.length,'cyclic hierarchy');j=parents[j];}}
  const skin=bind.doc.skins[0], joints=skin.joints, inverse=bind.accessor(skin.inverseBindMatrices);
  assert.equal(joints.length,role==='nia-rainpaw'?32:29);
  const boundNodes=bind.doc.nodes.filter(n=>n.skin===0 && Number.isInteger(n.mesh));
  assert.equal(boundNodes.length,1);
  const verts=[];
  let weightError=0;
  for(const p of bind.doc.meshes[boundNodes[0].mesh].primitives){
    const a=p.attributes, ps=bind.accessor(a.POSITION), js=bind.accessor(a.JOINTS_0), ws=bind.accessor(a.WEIGHTS_0);
    assert(ps.length===js.length && ps.length===ws.length);
    for(let i=0;i<ps.length;i++){
      assert(js[i].every(j=>Number.isInteger(j)&&j>=0&&j<joints.length) && ws[i].every(w=>Number.isFinite(w)&&w>=0));
      weightError=Math.max(weightError,Math.abs(ws[i].reduce((s,w)=>s+w,0)-1));
      const foot=ps[i][1]<.08 ? (ps[i][0]<0?0:1) : -1;
      verts.push({p:ps[i],j:js[i],w:ws[i],foot});
    }
  }
  const rest=worldPose(nodes,parents,new Map(),0);
  const restMesh=skinned(verts,joints.map((i,j)=>mult(rest[i],inverse[j])),true);
  assert(restMesh.feet.every(Number.isFinite),'no measured sole vertices');
  const outliers=[], byMetric={};
  function flag(metric,test,value,threshold,where) {
    if(!test)return;
    const severity=Number.isFinite(value)?Math.abs(value-threshold):Infinity;
    const row={...where,metric,value:Number.isFinite(value)?value:null,threshold,severity:Number.isFinite(severity)?severity:null};
    outliers.push(row);
    (byMetric[metric]??=[]).push(row);
  }
  const atBind={clip:'bind',frame:0,seconds:0,joint:'mesh'};
  flag('bindMeshError',restMesh.maxBindError>limits.bindMeshErrorM,restMesh.maxBindError,limits.bindMeshErrorM,atBind);
  flag('bindWeightSum',weightError>limits.bindWeightSum,weightError,limits.bindWeightSum,atBind);
  const p=(w,n)=>position(w[ids[n]]);
  const clipStats=[];
  assert.equal(motion.doc.animations.length,16);
  let frameCount=0, jointCount=0;
  for(const clip of motion.doc.animations){
    const tracks=new Map();
    let times;
    for(const c of clip.channels){
      const s=clip.samplers[c.sampler], ts=motion.accessor(s.input).map(a=>a[0]);
      if(times)assert.deepEqual(ts,times,`${clip.name}: non-common key times cannot be indexed`);
      else{assert(ts.every((t,i)=>Number.isFinite(t)&&(!i||t>ts[i-1])));times=ts;}
      assert.equal(s.interpolation??'LINEAR','LINEAR');
      const joint=tracks.get(c.target.node)??new Map(); tracks.set(c.target.node,joint);
      assert(!joint.has(c.target.path));joint.set(c.target.path,{values:motion.accessor(s.output)});
    }
    assert(times?.length>1);
    let prev, minDet=Infinity,maxLen=0,maxTurn=0,maxGround=0, minMesh=[Infinity,Infinity,Infinity], maxMesh=[-Infinity,-Infinity,-Infinity];
    const ranges={};
    function extent(name,val){
      const t=ranges[name]??[Infinity,-Infinity];t[0]=Math.min(t[0],val);t[1]=Math.max(t[1],val);ranges[name]=t;
    }
    const start=outliers.length;
    for(let frame=0;frame<times.length;frame++){
      frameCount++;jointCount+=joints.length;
      const seconds=times[frame], dt=frame?seconds-times[frame-1]:0;
      const where={clip:clip.name,frame,seconds};
      const w=worldPose(nodes,parents,tracks,frame);
      for(const i of joints){
        const joint=nodes[i].name, d=det(w[i]);
        if(w[i].some(v=>!Number.isFinite(v)) || !(d>0)){
          flag('invalidJointMatrix',true,d,0,{...where,joint});continue;
        }
        minDet=Math.min(minDet,d);
        flag('nonRigidDeterminant',Math.abs(d-1)>limits.determinantError,d,1,{...where,joint});
        if(parents[i]>=0){
          const l=len(sub(position(w[i]),position(w[parents[i]])));
          const base=len(sub(position(rest[i]),position(rest[parents[i]])));
          const e=Math.abs(l-base);
          if(joint==='Hips')extent('hipsParentLengthM',l);
          else {maxLen=Math.max(maxLen,e);flag('jointLength',e>limits.jointLengthM,e,limits.jointLengthM,{...where,joint});}
        }
        const qs=tracks.get(i)?.get('rotation')?.values;
        if(qs && frame){
          const d=Math.abs(dot(normq(qs[frame-1]),normq(qs[frame])));
          const deg=2*Math.acos(Math.min(1,d))*180/Math.PI;
          maxTurn=Math.max(maxTurn,deg);
          const threshold=limits.adjacentLocalDeg60Hz*dt*60;
          flag('jointRotationStep',deg>threshold,deg,threshold,{...where,joint});
        }
      }
      const root=p(w,'Root'), hips=p(w,'Hips');
      const moved=Math.hypot(root[0]-rest[ids.Root][12],root[2]-rest[ids.Root][14]);
      flag('rootHorizontal',moved>limits.rootHorizontalM,moved,limits.rootHorizontalM,where);
      if(prev){
        const gap=len(sub(hips,prev));
        flag('hipsStep',gap>limits.hipsAdjacentM60Hz*dt*60,gap,limits.hipsAdjacentM60Hz*dt*60,where);
      }
      prev=hips;extent('rootY',root[1]);extent('hipsY',hips[1]);
      for(const [limb,[a,b,c]] of Object.entries(kinematics))
        extent(`${limb}BendDeg`,angle(sub(p(w,a),p(w,b)),sub(p(w,c),p(w,b))));
      const mesh=skinned(verts,joints.map((i,j)=>mult(w[i],inverse[j])));
      flag('nonfiniteMesh',mesh.nonfinite>0,mesh.nonfinite,0,where);
      for(let i=0;i<3;i++){
        minMesh[i]=Math.min(minMesh[i],mesh.min[i]);maxMesh[i]=Math.max(maxMesh[i],mesh.max[i]);
        const span=mesh.max[i]-mesh.min[i];
        flag('meshExtent',span>limits.meshExtentM,span,limits.meshExtentM,{...where,axis:'XYZ'[i]});
      }
      const ground=Math.min(...mesh.feet);
      maxGround=Math.max(maxGround,Math.abs(ground));
      flag('lowestFootGround',Math.abs(ground)>limits.footGroundM,ground,
        ground>=0?limits.footGroundM:-limits.footGroundM,where);
      extent('leftSoleY',mesh.feet[0]);extent('rightSoleY',mesh.feet[1]);
      const grip=p(w,'WeaponGrip'), tip=p(w,'WeaponTip'), sg=p(w,'ShieldGrip'), sf=p(w,'ShieldFront');
      const hand=p(w,'LeftHandSocket'), draw=p(w,'RightHandSocket');
      const sword=unit(sub(tip,grip)), shield=unit(sub(sf,sg)), bowLimb=unit(sub(transform(w[ids.LeftHandSocket],[0,1,0]),hand));
      const axisDot=dot(sword,unit(sub(p(w,'RightWrist'),p(w,'RightElbow'))));
      const hiltGap=len(sub(sum(grip,mul(sword,-.08)),draw)), shieldGap=len(sub(sum(sg,mul(shield,-.115)),hand));
      const drawSpan=len(sub(hand,draw));
      // Canonical bow local Y is the live socket's orientation delta applied
      // to bind-world Y; the bind's raw internal / DCC quaternion is not that axis.
      const restHand=rest[ids.LeftHandSocket];
      const bindUp=[restHand[1],restHand[5],restHand[9]];
      const stableLimb=unit(sub(transform(w[ids.LeftHandSocket],bindUp),hand));
      const bowAimDot=Math.abs(dot(stableLimb,unit(sub(hand,draw))));
      for(const [name,value] of Object.entries({swordForearmDot:axisDot,rawShieldForwardDot:shield[2],
        swordHiltGapM:hiltGap,rawShieldHandleGapM:shieldGap,bowHandSpanM:drawSpan,bowLimbAimAbsDot:bowAimDot,
        rawBowBoneUpDot:bowLimb[1],swordMarkerLengthM:len(sub(tip,grip)),shieldMarkerLengthM:len(sub(sf,sg))}))extent(name,value);
      if(clip.name.startsWith('SwordShield')){
        flag('swordForearmDot',axisDot<limits.swordForearmDot,axisDot,limits.swordForearmDot,where);
        flag('rawSwordHandleGap',hiltGap>limits.weaponHandleGapM,hiltGap,limits.weaponHandleGapM,where);
      }
      if(clip.name==='SwordShieldGuard'){
        flag('rawShieldForward',shield[2]<limits.guardForwardDot,shield[2],limits.guardForwardDot,where);
        flag('rawShieldHandleGap',shieldGap>limits.weaponHandleGapM,shieldGap,limits.weaponHandleGapM,where);
      }
      if(clip.name==='BowDraw' || clip.name==='BowRelease')
        flag('rawBowAimOverlap',bowAimDot>limits.bowLimbAimAbsDot,bowAimDot,limits.bowLimbAimAbsDot,where);
    }
    const startTime=times[0], endTime=times.at(-1);
    const anchors=Array.from({length:21},(_,i)=>{
      const progressPct=i*5, seconds=startTime+(endTime-startTime)*i/20;
      const next=times.findIndex(t=>t>seconds);
      const key=next>0?next-1:times.length-1;
      const alpha=next>0?(seconds-times[key])/(times[next]-times[key]):0;
      const w=worldPose(nodes,parents,tracks,key,alpha);
      const mesh=skinned(verts,joints.map((j,k)=>mult(w[j],inverse[k])));
      const sg=p(w,'ShieldGrip'),sf=p(w,'ShieldFront'), hg=p(w,'WeaponGrip'), ht=p(w,'WeaponTip');
      const lh=p(w,'LeftHandSocket'),rh=p(w,'RightHandSocket'), sword=unit(sub(ht,hg)),shield=unit(sub(sf,sg));
      const restHand=rest[ids.LeftHandSocket], bindUp=[restHand[1],restHand[5],restHand[9]];
      const bowLimb=unit(sub(transform(w[ids.LeftHandSocket],bindUp),lh));
      return {progressPct,seconds,key,alpha,root:p(w,'Root'),hips:p(w,'Hips'),feetY:mesh.feet,
        meshMin:mesh.min,meshMax:mesh.max,minDet:Math.min(...joints.map(j=>det(w[j]))),
        swordForearmDot:dot(sword,unit(sub(p(w,'RightWrist'),p(w,'RightElbow')))),
        swordHandleGapM:len(sub(sum(hg,mul(sword,-.08)),rh)), shieldForwardDot:shield[2],
        shieldHandleGapM:len(sub(sum(sg,mul(shield,-.115)),lh)), bowHandSpanM:len(sub(lh,rh)),
        bowLimbAimAbsDot:Math.abs(dot(bowLimb,unit(sub(lh,rh))))};
    });
    clipStats.push({clip:clip.name,frames:times.length,duration:endTime-startTime,minDet,maxLen,maxTurn,maxGround,minMesh,maxMesh,ranges,anchors,
      outliers:outliers.length-start});
  }
  const flags=Object.fromEntries(Object.entries(byMetric).map(([name,rows])=>{
    const strongest=[...rows].sort((a,b)=>(b.severity??Infinity)-(a.severity??Infinity)).slice(0,5);
    const runs=[];
    for(const cur of rows){
      const last=runs.at(-1);
      if(last && last.clip===cur.clip && last.joint===cur.joint && last.axis===cur.axis && last.lastFrame+1===cur.frame){
        last.lastFrame=cur.frame;last.lastSeconds=cur.seconds;
      } else runs.push({clip:cur.clip,joint:cur.joint,axis:cur.axis,firstFrame:cur.frame,lastFrame:cur.frame,
        firstSeconds:cur.seconds,lastSeconds:cur.seconds});
    }
    return [name,{count:rows.length,strongest,runs}];
  }));
  return {role,modelSha256:bind.hash,motionSha256:motion.hash,frameCount,jointCount,skinVertices:verts.length,restMesh,
    weightError,clipStats,flags,...(detail?{outliers}: {})};
}

console.log(JSON.stringify({basis:'target model meters; raw-key scan + 21 separately evaluated 5% anchors per clip, not presented frames',
  diagnostic:'equipment metrics use raw GLB markers; runtime grip calibration may intentionally supersede them',
  limits,actors:Object.entries(receipt.assets).map(([role,item])=>actor(role,item))}));
