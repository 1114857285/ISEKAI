// Inspect exported bytes and pinned geometry independently. No runtime or asset registration.
import {readFileSync,writeFileSync} from 'node:fs';
import {createHash} from 'node:crypto';
import assert from 'node:assert/strict';
const here=n=>new URL(n,import.meta.url);
const repo=n=>new URL(`../../../../../../${n}`,import.meta.url);
const read=(n)=>readFileSync(repo(n));
const sha=b=>createHash('sha256').update(b).digest('hex');
const round=x=>+x.toFixed(7);
const resultName='assets.candidate.v1.json';
const assetMeta=JSON.parse(readFileSync(here(resultName)));
const source=JSON.parse(readFileSync(here('west-apron.authoring.v1.json')));
const root='Res/IsekaiSandbox/GreenfallDoubleBridge/';
const baseline=read(root+'whole-town-north-valley-r2.binding.json');
assert.equal(sha(baseline),assetMeta.bindReferenceSha256);
const binding=JSON.parse(baseline),terrain=read(root+'TownGround/NorthValleyR1/greenfall-double-bridge-town.dxterrain');
const [gridX,gridZ]=[349.5,-136.5],pitch=1.125;
assert.equal(sha(terrain),assetMeta.terrainSha256);
const ht=terrain.toString('utf8').split(/\r?\n/u).filter(s=>s.startsWith('heightRow')).map(s=>s.split('=')[1].split(',').map(Number));
function height(x,z){
  const iFloat=(x-gridX)/pitch,jFloat=(z-gridZ)/pitch,i=Math.floor(iFloat),j=Math.floor(jFloat),u=iFloat-i,v=jFloat-j;
  let total=0;
  if(u>=v){total+=(1-u)*ht[j][i];total+=(u-v)*ht[j][i+1];total+=v*ht[j+1][i+1];}
  else{total+=(1-v)*ht[j][i];total+=(v-u)*ht[j+1][i];total+=u*ht[j+1][i+1];}
  return total;
}
function examine(asset){
  const b=read(asset.path),jsonLength=b.readUInt32LE(12),binHeader=20+jsonLength,offset=binHeader+8,
    binLength=b.readUInt32LE(binHeader),doc=JSON.parse(b.subarray(20,binHeader));
  assert.equal(sha(b),asset.sha256);assert.equal(b.readUInt32LE(0),0x46546c67);assert.equal(b.readUInt32LE(4),2);
  assert.equal(b.readUInt32LE(8),b.length);assert.equal(b.readUInt32LE(16),0x4e4f534a);
  assert.equal(b.readUInt32LE(binHeader+4),0x004e4942);assert.equal(binLength+offset,b.length);
  assert.equal(jsonLength%4,0);assert.equal(binLength%4,0);assert.equal(doc.buffers[0].byteLength,binLength);
  assert.equal(doc.meshes.length,1);assert.equal(doc.materials.length,asset.materials);assert.deepEqual(doc.nodes,[{mesh:0}]);
  assert(!doc.buffers[0].uri&&!doc.images?.length&&!doc.extensionsUsed?.length);
  const verts=[],localBounds={min:[Infinity,Infinity,Infinity],max:[-Infinity,-Infinity,-Infinity]};
  const readAcc=(id,n)=>{
    const a=doc.accessors[id],v=doc.bufferViews[a.bufferView],begin=offset+(v.byteOffset??0)+(a.byteOffset??0);
    assert.equal(a.componentType,5126);assert.equal(begin%4,0);assert(!a.sparse&&!a.normalized&&v.buffer===0);
    assert(begin+a.count*n*4<=b.length);
    return {count:a.count,at:i=>Array.from({length:n},(_,j)=>b.readFloatLE(begin+(i*n+j)*4))};
  };
  for(const p of doc.meshes[0].primitives){
    assert(p.indices===undefined);
    const P=readAcc(p.attributes.POSITION,3),N=readAcc(p.attributes.NORMAL,3),UV=readAcc(p.attributes.TEXCOORD_0,2),material=doc.materials[p.material].name;
    assert(P.count%3===0&&UV.count===P.count&&N.count===P.count);
    const point=(i)=>P.at(i).map((v,j)=>{
      localBounds.min[j]=Math.min(localBounds.min[j],v);localBounds.max[j]=Math.max(localBounds.max[j],v);
      return v+asset.worldPosition[j];
    });
    for(let i=0;i<P.count;i+=3)verts.push({normal:N.at(i),points:[point(i),point(i+1),point(i+2)],material});
  }
  assert.deepEqual(localBounds,asset.localBounds);assert.equal(verts.length,asset.triangles);
  return verts;
}

const apron=examine(assetMeta.assets[0]),sign=examine(assetMeta.assets[1]);
let topTri=0,capSamples=0,low=Infinity,high=-Infinity,beforeSillX=-Infinity,sillTop=-Infinity,leastUp=1;
for(const t of apron){
  if(t.material==='earthFacing')continue;
  assert(t.normal[1]>0,'all cap and bevel faces must face away from the underlying ground');
  leastUp=Math.min(t.normal[1],leastUp);
  const p=t.points;
  topTri++;
  for(let i=0;i<7;i++)for(let j=0;j+i<7;j++){
    const u=i/6,v=j/6,w=1-u-v,x=p[0][0]*u+p[1][0]*v+p[2][0]*w,y=p[0][1]*u+p[1][1]*v+p[2][1]*w,z=p[0][2]*u+p[1][2]*v+p[2][2]*w;
    const delta=y-height(x,z);low=Math.min(low,delta);high=Math.max(high,delta);beforeSillX=Math.max(beforeSillX,x);
    if(x>=source.apron.stopX-.04)sillTop=Math.max(sillTop,y);
    assert(delta>.0038&&delta<.0151,`paver appears coplanar or raised ${x},${z},${delta}`);
    capSamples++;
  }
}
assert(beforeSillX<source.westDoor.at[0]-.055&&sillTop<source.westDoor.at[1]);
const positive=sign.filter(t=>t.material==='signCut'&&t.normal[2]>.97),negative=sign.filter(t=>t.material==='signCut'&&t.normal[2]<-.97);
assert(positive.length>10&&negative.length===positive.length,'tankard relief must have independently wound outward-facing geometry on both sides');
const seat=assetMeta.assets[1],min=seat.boundsWorld.min,max=seat.boundsWorld.max,
 signGround=[-1,1].flatMap(s=>[-1,1].map(t=>height(seat.worldPosition[0]+s*source.cue.baseWidth*.5,seat.worldPosition[2]+t*source.cue.baseDepth*.5)));
assert(Math.min(...signGround)>min[1]+.026,'sign stone base must actually embed into terrain at all four corners');
assert(min[2]>source.westDoor.at[2]+source.westDoor.width*.5);
const floor=binding.hulls.find(h=>h.id===source.westDoor.supportOwner);
assert(floor.ground&&Math.abs(floor.at[1]+floor.size[1]/2-source.westDoor.at[1])<1e-7);
assert(!binding.instances.some(a=>assetMeta.assets.some(n=>a.id===n.id)),'R2 must not mount either new asset');
const oldInn=binding.interiorReplacements.find(x=>x.buildingId==='inn');
assert(oldInn.door.width>=2.59&&oldInn.services.some(s=>s.id==='Isekai.Greenfall.Tavern.Interact.Counter'));
const report={scope:'offline standalone resource checks; no loading, gameplay or final visual claims',manifestSha256:sha(readFileSync(here(resultName))),
  ok:true,candidateNotMountedOnR2:true,terrainSha256:assetMeta.terrainSha256,
  apron:{triangles:apron.length,topTri,actualGLBTopSamples:capSamples,clearAboveTerrainMeters:[round(low),round(high)],minimumCapOrBevelNormalY:round(leastUp),
    nearestXToThreshold:round(beforeSillX),remainingToOriginalThresholdMeters:round(source.westDoor.at[0]-beforeSillX),peakLast40mmWorldY:round(sillTop),
    existingNativeFloorY:source.westDoor.at[1],sourceFloorOwner:floor.id},
  sign:{triangles:sign.length,actualOutwardTankardCapTriangles:[positive.length,negative.length],supportedCornersWorldY:signGround.map(round),
    assetWorldY:[min[1],max[1]],originalWestDoorClearanceNotChanged:true}};
writeFileSync(here('mesh-inspection.json'),JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify(report));
