// Read installed source keys to schedule exact 60 Hz animation-bench anchors.
// This is a source-time plan, not native frame or quality evidence.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createHash } from 'node:crypto';
import { resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = fileURLToPath(new URL('../../', import.meta.url));
const assets = 'Res/Model/Character/AdventurerBefore/';
const cases = new Map();
const banks = new Map();
for (const line of readFileSync(resolve(root,'IsekaiAnimationTestWeaponCases.inc'),'utf8').split(/\r?\n/)) {
  const m = /^ISEKAI_WEAPON_CASE\("(hero-[a-z0-9-]+)","([A-Za-z0-9]+)",([A-Za-z]+),(true|false)\)$/.exec(line);
  if (m) {
    const bank = ['Spear','Staff'].includes(m[3]) ? 'wayfarer-longhaft-motion' :
      ['FreeSword','Knife','DualKnife','Axe'].includes(m[3]) ? 'wayfarer-closearms-motion' :
      ['GreatSword','Halberd','Maul'].includes(m[3]) ? 'wayfarer-heavyarms-motion' :
      ['Crossbow','Focus'].includes(m[3]) ? 'wayfarer-compactarms-combat-motion' : 'player-wayfarer-combat-motion';
    cases.set(m[1],{id:m[1],clip:m[2],gear:m[3],file:assets+bank+'.glb',loop:m[4]==='true'});
  } else assert(!line.trim() || line.startsWith('//'),line);
}
for (const [id,clip,gear,loop] of [
  ['hero-guard','SwordShieldGuard','SwordShield',false], ['hero-sword-light','SwordShieldLight','SwordShield',false],
  ['hero-sword-light2','SwordShieldLight2','SwordShield',false], ['hero-sword-heavy','SwordShieldHeavy','SwordShield',false],
  ['hero-sword-thrust','SwordShieldThrust','SwordShield',false], ['hero-shield-shove','SwordShieldShove','SwordShield',false],
  ['hero-idle','SwordShieldIdle','SwordShield',true], ['hero-walk','SwordShieldWalk','SwordShield',true],
  ['hero-run','SwordShieldRun','SwordShield',true],
  ['nia-draw','BowDraw','NiaBow',false], ['nia-release','BowRelease','NiaBow',false],
  ['nia-overdraw','BowOverdraw','NiaBow',false],
  ['nia-aim-walk','BowAimWalk','NiaBow',true],
]) cases.set(id,{id,clip,gear,loop,file:assets+(gear==='NiaBow'?'nia-rainpaw':'player-wayfarer')+'-combat-motion.glb'});

function readBank(path) {
  if (banks.has(path)) return banks.get(path);
  const b=readFileSync(resolve(root,path)), end=20+b.readUInt32LE(12);
  assert(b.toString('ascii',0,4)==='glTF' && b.readUInt32LE(4)===2 &&
    b.readUInt32LE(end+4)===0x004e4942 && end+8+b.readUInt32LE(end)===b.length, path);
  const j=JSON.parse(b.toString('utf8',20,end));
  const out={j,b,start:end+8,sha256:createHash('sha256').update(b).digest('hex')};
  banks.set(path,out);
  return out;
}
function plan(c) {
  const {j,b,start,sha256}=readBank(c.file);
  const matches=j.animations.filter(a=>a.name===c.clip);
  assert.equal(matches.length,1,c.clip);
  const tracks=[...new Set(matches[0].samplers.map(s=>s.input))].map(i=>{
    const a=j.accessors[i],v=j.bufferViews[a.bufferView];
    assert(a.type==='SCALAR' && a.componentType===5126 && a.count>=2 && !a.sparse);
    const offset=start+(v.byteOffset??0)+(a.byteOffset??0),stride=v.byteStride??4;
    const keys=Array.from({length:a.count},(_,k)=>b.readFloatLE(offset+k*stride));
    assert(keys[0]===0 && keys.every((x,k)=>Number.isFinite(x) && (!k || x>keys[k-1])),c.clip);
    return keys;
  });
  const duration=Math.max(...tracks.map(t=>t.at(-1)));
  const finalTick=Math.ceil(duration*60-0.00001);
  assert(finalTick>0 && finalTick<=360,c.clip);
  const snaps=new Map();
  for(let percent=0;percent<=100;percent+=5) {
    const requested=duration*percent/100;
    const regular=Math.round(requested*60);
    const tick=percent===100 || Math.abs(duration-requested)+1e-8<Math.abs(regular/60-requested)
      ? finalTick : Math.min(regular,finalTick);
    const sampleSeconds=Math.min(tick/60,duration);
    assert(Math.abs(sampleSeconds-requested)<=1/120+0.00001,c.clip);
    if(!snaps.has(tick))snaps.set(tick,{tick,sampleSeconds,percents:[]});
    snaps.get(tick).percents.push(percent);
  }
  return {...c,sha256,duration,finalTick,sourceKeys:Math.max(...tracks.map(t=>t.length)),anchors:[...snaps.values()]};
}
export function weaponAnimationPlan(id) {
  return cases.has(id) ? plan(cases.get(id)) : null;
}
if (process.argv[1] && pathToFileURL(resolve(process.argv[1])).href===import.meta.url) {
  const ids=process.argv.slice(2);
  console.log(JSON.stringify((ids.length?ids.map(id=>{assert(cases.has(id),id);return cases.get(id)}):[...cases.values()]).map(plan)));
}
