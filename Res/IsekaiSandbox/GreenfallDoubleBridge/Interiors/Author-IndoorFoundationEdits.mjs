// Derive Isekai-only foundation sculpt deltas against the *original* pinned
// outdoor grid. Leaves the active terrain and SDK outputs untouched. Combiner
// must apply them exactly once, refuse changed base samples and run the real
// protected-road, portal, actor and camera gates on the combined terrain.
import {readFileSync,writeFileSync} from 'node:fs';
import {createHash} from 'node:crypto';
import {fileURLToPath} from 'node:url';
import {resolve} from 'node:path';
import assert from 'node:assert/strict';
const root=fileURLToPath(new URL('../../../..',import.meta.url));
const parent='Res/IsekaiSandbox/GreenfallDoubleBridge/';
const asset=parent+'TownGround/greenfall-double-bridge-town.dxterrain';
const author=parent+'TownGround/ground-authoring.json';
const reads=p=>readFileSync(resolve(root,p));
const sha=b=>createHash('sha256').update(b).digest('hex');
const read=p=>JSON.parse(reads(p));
const {origin,spacing:step,n,sha256}=read(author);
const bytes=reads(asset);assert.equal(sha(bytes),sha256);
const terrainRows=b=>b.toString('utf8').split(/\r?\n/u).filter(l=>l.startsWith('heightRow')).map(l=>l.slice(l.indexOf('=')+1).split(',').map(Number));
const base=terrainRows(bytes),work=base.map(r=>r.slice());assert(base.length===n&&base.every(r=>r.length===n));
function h(grid,x,z){
  const [u,v]=[(x-origin[0])/step,(z-origin[1])/step],i=Math.floor(u),j=Math.floor(v),a=u-i,b=v-j;
  const [bl,br,tl,tr]=[grid[j][i],grid[j][i+1],grid[j+1][i],grid[j+1][i+1]];
  return b>=a?bl+(tr-tl)*a+(tl-bl)*b:bl+(br-bl)*a+(tr-br)*b;
}
const contains=(floors,x,z,expand=0)=>floors.filter(f=>{
  const [[fx, ,fz],[w, ,d]]=[f.worldCenter,f.sizeMeters];
  return Math.abs(x-fx)<=w*.5+expand&&Math.abs(z-fz)<=d*.5+expand;
});
const patch=[], buildings=[];
const apothecaryPatch=parent+'TownGround/ApothecaryFoundationR1/greenfall-double-bridge-town.dxterrain';
const ap=terrainRows(reads(apothecaryPatch));
assert.equal(read(parent+'TownGround/ApothecaryFoundationR1/foundation-authoring.json').baseSha256,sha256);
const set=(i,j,value,id)=>{
  value=Number(value.toFixed(6));
  if(value===work[j][i])return;
  assert.equal(work[j][i],base[j][i],`foundation edits overlap at ${i},${j}`);
  work[j][i]=value;patch.push({i,j,baseHeight:base[j][i],height:value,buildingId:id});
};
for(let j=0;j<n;j++)for(let i=0;i<n;i++)set(i,j,ap[j][i],'apothecary');
for(const id of ['apothecary','inn','warehouse','merchant','smith','repair-home']){
  const binding=parent+'Interiors/'+id+'/binding.json';
  const data=read(binding),floors=data.colliders.filter(x=>x.role==='Ground');
  const door=data.door.at;
  const start=patch.length;
  if(!['apothecary','merchant'].includes(id))for(let j=0;j<n;j++)for(let i=0;i<n;i++){
    const x=origin[0]+i*step,z=origin[1]+j*step;
    // A 1.125m source cell can straddle the last fifth of the finished
    // floor, so the fill can extend one sample into the building's sign-off
    // footing. Protect the outdoor approach, not the inside half of the
    // threshold circle (otherwise high source points leak under the sill).
    const facing=(x-door[0])*data.door.outward[0]+(z-door[2])*data.door.outward[2];
    const tangent=-(x-door[0])*data.door.outward[2]+(z-door[2])*data.door.outward[0];
    if(['warehouse','repair-home'].includes(id)&&facing>0&&facing<=.95&&Math.abs(tangent)<=data.door.width*.5+.55) {
      // A local apron dressing under the original door approaches, not
      // a slab over the road, elimination of the transition, or relocation.
      set(i,j,Math.max(base[j][i],Math.min(base[j][i]+.045,door[1]-.024)),id);
      continue;
    }
    if(facing>0&&Math.hypot(x-door[0],z-door[2])<2.20)continue;
    const inside=contains(floors,x,z,1.09);if(!inside.length)continue;
    const top=Math.min(...inside.map(f=>f.worldCenter[1]+f.sizeMeters[1]/2));
    const insideSill=facing<=0&&facing>=-.95&&Math.abs(tangent)<=data.door.width*.5+.60;
    set(i,j,Math.min(base[j][i],top-(insideSill?.021:.054)),id);
  }
  let penetrationBefore=-Infinity,penetrationAfter=-Infinity,at=null;
  for(const f of floors){
    const [[x,y,z],[w,sy,d]]=[f.worldCenter,f.sizeMeters],top=y+sy/2;
    for(let i=x-w/2+.125;i<=x+w/2-.125;i+=.10)for(let j=z-d/2+.125;j<=z+d/2-.125;j+=.10){
      const before=h(base,i,j)-top,after=h(work,i,j)-top;
      penetrationBefore=Math.max(before,penetrationBefore);
      if(after>penetrationAfter){penetrationAfter=after;at=[i,j].map(c=>Number(c.toFixed(3)));}
    }
  }
  const seam=door[1]-h(work,door[0],door[2]);
  let maximumDoorSeam=0;
  for(let k=-data.door.width*.5+.375;k<=data.door.width*.5-.375;k+=.10)
    maximumDoorSeam=Math.max(maximumDoorSeam,Math.abs(door[1]-h(work,door[0]-data.door.outward[2]*k,door[2]+data.door.outward[0]*k)));
  const serviceAreas=data.services.map(s=>({id:s.id,at:s.at,
    actualSourceHeightAtFeet:h(work,s.at[0],s.at[2]),
    indoorFinishedFloorMinusBareHeight:s.at[1]-h(work,s.at[0],s.at[2])}));
  const issues=[];
  if(penetrationAfter>0.008)issues.push('bare terrain still intersects near the floor edge, do not treat this patch as exact enclosure clearance');
  if(maximumDoorSeam>0.045)issues.push('sill envelope exceeds 4.5cm terrain-to-slab transition budget');
  buildings.push({id,bindingSha256:sha(reads(binding)),changedSamples:id==='apothecary'?patch.filter(p=>p.buildingId===id).length:patch.length-start,
    penetrationBefore,penetrationAfter,maxResidualWorldXZ:at,doorCentreSeamMeters:seam,maximumDoorSeam,serviceAreas,issues});
}
assert(!patch.some(p=>!['apothecary','warehouse','repair-home'].includes(p.buildingId)&&p.height>p.baseHeight));
const town=read('Docs/MapBriefs20261122/GreenfallMarketTown/town-design.v1.json');
const protectedFacilities=new Set(['apothecary','inn','warehouse','merchant','smith','repair-home']);
const routeImpact=town.routes.map(route=>{
  let maximumHeightDelta=0, at=null;
  for(let k=1;k<route.points.length;k++){
    const a=route.points[k-1],b=route.points[k],d=Math.hypot(b[0]-a[0],b[1]-a[1]);
    const [wx,wz]=[-(b[1]-a[1])/d,(b[0]-a[0])/d],steps=Math.max(1,Math.ceil(d/.10));
    for(let i=0;i<=steps;i++)for(const side of [-route.width*.5,0,route.width*.5]){
      const x=394+a[0]+(b[0]-a[0])*i/steps+wx*side,z=-113+a[1]+(b[1]-a[1])*i/steps+wz*side;
      // The last two metres before a genuine doorway are handled by that
      // threshold's signed portal check, not by the rest-of-road check.
      if(protectedFacilities.has(route.endsAt)&&Math.hypot(x-b[0]-394,z-b[1]+113)<2.0&&k+1===route.points.length)continue;
      const diff=Math.abs(h(work,x,z)-h(base,x,z));if(diff>maximumHeightDelta){maximumHeightDelta=diff;at=[x,z];}
    }
  }
  return {id:route.id,maximumHeightDelta,at};
});
const result={schema:'isekai.greenfall.interior_foundation_sculpt.v1',status:'offline_composition_deltas_not_runtime_verified',
  base:{path:asset,sha256,origin,spacing:step,n},sampleDiagonal:'00_to_11',sampleStepMeters:.10,
  patch,buildings,routeImpact};
writeFileSync(resolve(root,parent+'Interiors/foundation-edits.v1.json'),JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify({samples:patch.length,buildings:buildings.map(({id,changedSamples,penetrationBefore,penetrationAfter,doorCentreSeamMeters,issues})=>({id,changedSamples,penetrationBefore,penetrationAfter,doorCentreSeamMeters,issues}))},null,2));
