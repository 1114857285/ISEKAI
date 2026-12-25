// Offline asset inspection; the renderer and native physics are not exercised.
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync,writeFileSync} from 'node:fs';
const p=(n)=>new URL(n,import.meta.url);
const get=n=>readFileSync(p(n));
const sha=b=>createHash('sha256').update(b).digest('hex');
const input=JSON.parse(get('./south-elevation.authoring.json'));
const authoring=JSON.parse(get('./authoring-check.json'));
assert.equal(sha(get('./inn-architecture-south-r1.glb')),authoring.asset.sha256);
assert.equal(sha(get('./binding.candidate.v1.json')),authoring.bindingSha256);
assert.equal(sha(get('../binding-batched.v1.json')),input.baseline.bindingSha256);
assert.equal(sha(get('../render-batches/architecture.glb')),input.baseline.architectureSha256);

function inspectContainer(b,strict=true){
  assert(b.length>=28,'GLB must contain JSON and BIN headers');
  assert.equal(b.readUInt32LE(0),0x46546c67,'GLB magic');
  assert.equal(b.readUInt32LE(4),2,'GLB version');
  assert.equal(b.readUInt32LE(8),b.length,'GLB total length');
  const jsonBytes=b.readUInt32LE(12),binHeader=20+jsonBytes,binOffset=binHeader+8;
  assert.equal(b.readUInt32LE(16),0x4e4f534a,'GLB JSON chunk type');
  assert(binOffset<=b.length,'GLB BIN header must be in bounds');
  if(strict)assert.equal(jsonBytes%4,0,`JSON byte length ${jsonBytes} is not 4-byte aligned`);
  const binBytes=b.readUInt32LE(binHeader);
  assert.equal(b.readUInt32LE(binHeader+4),0x004e4942,'GLB BIN chunk type');
  assert.equal(binOffset+binBytes,b.length,'GLB BIN chunk must end at total length');
  if(strict){
    assert.equal(binHeader%4,0,'BIN header offset alignment');
    assert.equal(binOffset%4,0,'BIN payload offset alignment');
    assert.equal(binBytes%4,0,'BIN size alignment');
    assert.equal(b.length%4,0,'total file alignment');
  }
  const doc=JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(b.subarray(20,binHeader)));
  assert.equal(doc.buffers.length,1,'expected the single packed internal buffer');
  assert.equal(doc.buffers[0].byteLength,binBytes,'expected this author asset BIN length to be exact');
  for(const v of doc.bufferViews){
    const off=v.byteOffset??0;
    assert(v.buffer===0&&off>=0&&off+v.byteLength<=binBytes,'buffer view range');
    if(strict)assert.equal((binOffset+off)%4,0,'absolute buffer view offset alignment');
  }
  return {doc,jsonBytes,binOffset,binBytes,binary:b.subarray(binOffset)};
}
const live10=get('./repro/live10-unaligned.glb'), live10Sha256='84417169e4da0b37ccd591a8e76a813717aec295b2fdbb187c7f3ed6e61e602e';
assert.equal(sha(live10),live10Sha256);
assert.throws(()=>inspectContainer(live10),/JSON byte length 13810 is not 4-byte aligned/);
// Read the preserved negative only after it is correctly refused. Compare the
// full parsed JSON and full vertex buffer, not just selected render statistics.
const refused=inspectContainer(live10,false);
const fixed=inspectContainer(get('./inn-architecture-south-r1.glb'));
assert.deepEqual(refused.doc,fixed.doc,'only alignment bytes may change');
assert(refused.binary.equals(fixed.binary),'alignment may not change any retained or new vertex data');

function triangles(name){
  const b=get(name),{binOffset:base,doc}=inspectContainer(b);
  return doc.meshes[0].primitives.flatMap(prim=>{
    const a=doc.accessors[prim.attributes.POSITION],v=doc.bufferViews[a.bufferView],start=base+(v.byteOffset??0)+(a.byteOffset??0),stride=v.byteStride??12;
    const ix=doc.accessors[prim.indices],iv=ix&&doc.bufferViews[ix.bufferView];
    const offset=ix&&(base+(iv.byteOffset??0)+(ix.byteOffset??0));
    const point=(i)=>{
      i=ix?(ix.componentType===5125?b.readUInt32LE(offset+4*i):b.readUInt16LE(offset+2*i)):i;
      return [0,4,8].map(k=>b.readFloatLE(start+i*stride+k));
    };
    return Array.from({length:(ix?.count??a.count)/3},(_,n)=>({material:doc.materials[prim.material].name,
      points:[0,1,2].map(k=>point(n*3+k))}));
  });
}
const before=triangles('../render-batches/architecture.glb'),after=triangles('./inn-architecture-south-r1.glb');
const round=n=>+n.toFixed(4);
function ray(triangles,axis,a,u,b,v){
  let best=null;
  for(const {points:[p,q,r],material} of triangles){
    const m=(q[a]-p[a])*(r[b]-p[b])-(r[a]-p[a])*(q[b]-p[b]);
    if(Math.abs(m)<1e-9)continue;
    const x=((u-p[a])*(r[b]-p[b])-(r[a]-p[a])*(v-p[b]))/m;
    const y=((q[a]-p[a])*(v-p[b])-(u-p[a])*(q[b]-p[b]))/m;
    if(x<-.000001||y<-.000001||x+y>1.000001)continue;
    const hit=p[axis]+(q[axis]-p[axis])*x+(r[axis]-p[axis])*y;
    if(!best||hit>best.hit)best={hit,material};
  }
  return best&&{...best,hit:round(best.hit)};
}
const south=(doc,x,y)=>ray(doc,2,0,x,1,y);
const apertures=input.upperGable.windows.map(({id,x,width,bottom,top})=>{
  const y=bottom+.56*(top-bottom),old=south(before,x-.16,y),closed=south(after,x-.16,y),
    plaster=south(after,x+width*.5+.13,y);
  assert.equal(old.hit,13.19);
  assert.match(closed.material,/^inn-south-(shutterPaint|oak)$/);
  assert.equal(plaster.material,'inn-south-gableLime');
  assert(plaster.hit-closed.hit>.085 && plaster.hit-closed.hit<.12);
  assert(closed.hit>old.hit);
  return {id,y:round(y),old,closed,plaster,actualCloseRecessMeters:round(plaster.hit-closed.hit)};
});
// The sampled inside-light boundary, all rules for collision and service, and
// the entire unchanged mesh outside the editing region are distinct checks.
const westSamples=[];
const negativeX=(ts)=>ts.map(t=>({...t,points:t.points.map(([x,y,z])=>[-x,y,z])}));
const worldBefore=negativeX(before),worldAfter=negativeX(after);
for(const y of [.3,.9,1.5,1.9])for(const z of [-1.12,-.48,.06,.59,1.12]){
  const early=ray(worldBefore,0,1,y,2,z),late=ray(worldAfter,0,1,y,2,z);
  assert.deepEqual(early,late);
  westSamples.push({localYZ:[y,z],westFirstVisibleLocalX:early?round(-early.hit):null});
}
const outerGround=[];
for(let x=.20;x<26.99;x+=.10)for(const y of [.048,.18,.412,.612,.723,1,1.85]){
  const h=south(after,x,y);
  assert(h&&h.hit>=13.10&&h.hit<=13.15);
  outerGround.push(h.hit);
}
const report={scope:'offline triangle intersection and identity checks only; not live visibility, light, collision, usability or performance',
  glbSha256:authoring.asset.sha256,bindingSha256:authoring.bindingSha256,
  glbByteAlignment:{jsonChunkBytes:fixed.jsonBytes,binOffsetBytes:fixed.binOffset,binChunkBytes:fixed.binBytes,
    binSha256:sha(fixed.binary),sameParsedJsonAndBinaryAsRejected:true,
    retainedRejection:{file:'repro/live10-unaligned.glb',sha256:live10Sha256,jsonChunkBytes:refused.jsonBytes,runtime:'NorthValleyLive10',strictOfflineValidation:'rejected'}},
  shutters:apertures,westFirstVisibleTrianglesUnchanged:westSamples,groundFacingSamples:{count:outerGround.length,
    near:Math.min(...outerGround),far:Math.max(...outerGround),accessibleProjectionBeyondOriginalOuterTimberMeters:.0225}};
writeFileSync(p('./triangles-check.json'),JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify({glbByteAlignment:report.glbByteAlignment,shutters:apertures,unchangedWestSamples:westSamples.length,ground:report.groundFacingSamples}));
