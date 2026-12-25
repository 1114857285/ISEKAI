// Independent before/after of sealed native samples, not a judgement of the
// normal game's animation blends or repeat of the actual contact simulation.
import assert from 'node:assert/strict';
import { createReadStream, existsSync, readFileSync, readdirSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { createInterface } from 'node:readline';
import { join, resolve } from 'node:path';

const [baselineIndex, repairedRoot, prefix = 'weapon-arm-repair-'] = process.argv.slice(2);
assert(baselineIndex && repairedRoot);
const read=p=>JSON.parse(readFileSync(p,'utf8').replace(/^\uFEFF/,''));
const prior=read(baselineIndex);
const byCase=new Map(prior.entries.map(e=>[e.id,e]));
const now = new Map();
for (const d of readdirSync(repairedRoot,{withFileTypes:true})) {
  if (!d.isDirectory() || !d.name.startsWith(prefix)) continue;
  const dir=resolve(repairedRoot,d.name), index=join(dir,'progress.json');
  if(!existsSync(index))continue;
  for (const e of read(index)) {
    const report=join(dir,e.id+'.review.json');
    if (e.state!=='verified_pose' || !existsSync(report)) continue;
    const current=read(report);
    if (!current.ok || !current.poseCoverageComplete) continue;
    const seal=read(join(e.run,'animation-test.run.json'));
    assert(seal.cleanup.processGone && seal.cleanup.protectedFilesUnchanged && seal.cleanup.temporaryEntityCount===0);
    assert.equal(seal.buildSha256,current.buildSha256);
    now.set(e.id,{id:e.id,run:e.run,report,seal,current});
  }
}

const selected=new Map();
function bind(run, frame) {
  if (!selected.has(run))selected.set(run,new Map());
  selected.get(run).set(frame,null);
}
const requests=[];
for(const [id,after] of now){
  const before=byCase.get(id);
  if(!before)continue; // additional cases (e.g. Nia overdraw) get native proof separately.
  const old=read(before.report);
  assert.equal(after.current.anchors.length,old.anchors.length,id);
  const byTick=new Map(old.anchors.map(a=>[a.tick,a]));
  for(const a of after.current.anchors){
    const b=byTick.get(a.tick);
    assert(b && a.poseFrameId && b.poseFrameId && a.sourceSeconds===b.sourceSeconds,id);
    bind(before.run,b.poseFrameId);bind(after.run,a.poseFrameId);
    requests.push({id,gear:before.gear,tick:a.tick,percent:a.targets[0].percent,
      before,beforeFrame:b.poseFrameId,after,afterFrame:a.poseFrameId});
  }
}
for(const [run,picks] of selected){
  const seal=read(join(run,'animation-test.run.json'));
  const stream=createReadStream(join(run,seal.trace.path));
  const hash=createHash('sha256');
  stream.on('data',part=>hash.update(part));
  for await(const line of createInterface({input:stream,crlfDelay:Infinity})){
    if(!line.startsWith('{"kind":"present",'))continue;
    const marker=/"frameId":(\d+),/.exec(line);
    if (marker && picks.has(Number(marker[1]))){
      const row=JSON.parse(line);
      assert.equal(row.sessionId,seal.sessionId);
      assert(row.authoredSkinPose);
      picks.set(Number(marker[1]),row.authoredSkinPose);
    }
  }
  assert.equal(hash.digest('hex'),seal.trace.sha256,'original trace digest changed');
  assert([...picks.values()].every(Boolean),'missing original native pose');
}
const summary={};
const matrixDelta=(a,b)=>Math.max(...a.map((n,i)=>Math.abs(n-b[i])));
const p=(m)=>m.slice(12,15);
const vsub=(a,b)=>a.map((n,i)=>n-b[i]);
const angle=(a,b)=>{
  const dot=a.reduce((v,x,i)=>v+x*b[i],0), d=Math.hypot(...a)*Math.hypot(...b);
  return Math.acos(Math.max(-1,Math.min(1,dot/d)))*180/Math.PI;
};
const arms=(name)=>/^(Left|Right)(Shoulder|Elbow|Wrist)$/.test(name);
const wrists=j=>['Left','Right'].map(s=>angle(vsub(p(j[s+'Wrist']),p(j[s+'Elbow'])),
  vsub(p(j[s+'HandSocket']),p(j[s+'Wrist']))));
for(const x of requests){
  const a=selected.get(x.before.run).get(x.beforeFrame), b=selected.get(x.after.run).get(x.afterFrame);
  const bow=x.gear==='Bow'||x.gear==='NiaBow';
  const foot=a.submittedJointMatrices, fix=b.submittedJointMatrices;
  assert.deepEqual(Object.keys(foot).sort(),Object.keys(fix).sort());
  const row=summary[x.id]??={gear:x.gear,count:0,oldWrist:[0,0],newWrist:[0,0],contiguousGripFramesCompared:0,
    unaffectedJointMaxMatrixDifference:0,weaponMaxMatrixDifference:0};
  const before=wrists(foot), after=wrists(fix);
  for(let i=0;i<2;i++){
    row.oldWrist[i]=Math.max(row.oldWrist[i],before[i]);
    row.newWrist[i]=Math.max(row.newWrist[i],after[i]);
  }
  row.count++;
  for(const n of Object.keys(foot)){
    if(arms(n) || (bow && /^(Left|Right)(HandSocket|Clavicle)$|^(Weapon(Grip|Tip)|Shield(Grip|Front))$/.test(n)) ||
      (x.id==='hero-spear-advance' && n==='LeftHandSocket'))continue;
    row.unaffectedJointMaxMatrixDifference=Math.max(row.unaffectedJointMaxMatrixDifference,
      matrixDelta(foot[n],fix[n]));
  }
  if(!bow){
    assert.deepEqual(a.equipmentWorldMatrices.map(v=>v.partId),b.equipmentWorldMatrices.map(v=>v.partId),x.id);
    row.contiguousGripFramesCompared++;
    for(let i=0;i<a.equipmentWorldMatrices.length;i++){
      row.weaponMaxMatrixDifference=Math.max(row.weaponMaxMatrixDifference,
        matrixDelta(a.equipmentWorldMatrices[i].world,b.equipmentWorldMatrices[i].world));
    }
  }
}
for(const s of Object.values(summary)){
  s.protectedInvariant=s.weaponMaxMatrixDifference<=.00002 && s.unaffectedJointMaxMatrixDifference<=.00002;
}
const drift=Object.entries(summary).filter(([,v])=>!v.protectedInvariant);
console.log(JSON.stringify({scope:'sealed_native_5pct_compare_not_gameplay',comparedCases:Object.keys(summary).length,
  comparedAnchors:requests.length,extraNativeCases:[...now.keys()].filter(id=>!byCase.has(id)),
  originalCasesStillMissing:[...byCase.keys()].filter(id=>!now.has(id)),drift,summary},null,2));
if(drift.length)process.exitCode=1;
