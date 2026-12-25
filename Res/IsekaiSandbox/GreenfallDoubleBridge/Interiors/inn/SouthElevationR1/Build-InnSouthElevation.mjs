// Local Isekai art revision. It cannot install this candidate or edit the live map.
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync,writeFileSync} from 'node:fs';
import {fileURLToPath} from 'node:url';

const path=(relative)=>fileURLToPath(new URL(relative,import.meta.url));
const read=(p)=>readFileSync(path(p));
const json=(p)=>JSON.parse(read(p));
const sha=(b)=>createHash('sha256').update(b).digest('hex');
const prefix='Res/IsekaiSandbox/GreenfallDoubleBridge/Interiors/inn/SouthElevationR1/';
const design=json('./south-elevation.authoring.json'), baseline=design.baseline;
const oldBinding=read('../binding-batched.v1.json'), source=read('../render-batches/architecture.glb');
assert.equal(sha(source),baseline.architectureSha256);
assert.equal(sha(oldBinding),baseline.bindingSha256);
const binding=JSON.parse(oldBinding);
const before=binding.assets.find(a=>a.id===baseline.architectureId);
assert.equal(before.sha256,baseline.architectureSha256);
assert.deepEqual(before.worldPosition,baseline.worldOrigin);
assert.equal(before.yawRadians,0);
assert.equal(source.readUInt32LE(0),0x46546c67);
assert.equal(source.readUInt32LE(4),2);
assert.equal(source.readUInt32LE(8),source.length);
const len=source.readUInt32LE(12),doc=JSON.parse(source.subarray(20,20+len)), at=len+28;
assert.equal(source.readUInt32LE(16),0x4e4f534a);
assert.equal(source.readUInt32LE(len+24),0x004e4942);
assert.equal(doc.meshes.length,1);
assert.deepEqual(doc.nodes,[{mesh:0}]);
assert(!doc.images?.length&&!doc.textures?.length&&!doc.extensionsUsed?.length);

const result={asset:{version:'2.0',generator:'Isekai Greenfall – inn south architecture'},scene:0,
  scenes:[{nodes:[0]}],nodes:[{mesh:0}],meshes:[{primitives:[]}],materials:[],accessors:[],bufferViews:[],buffers:[{byteLength:0}]};
const size={SCALAR:1,VEC2:2,VEC3:3,VEC4:4};
const chunks=[],bounds={min:[Infinity,Infinity,Infinity],max:[-Infinity,-Infinity,-Infinity]};
let offset=0,inputTriangles=0,removedLower=0,createdTriangles=0,retainedTriangles=0;
function accessor(id){
  const a=doc.accessors[id],v=doc.bufferViews[a.bufferView],width=size[a.type],
    stride=v.byteStride??(a.componentType===5123?2:4)*width,start=at+(v.byteOffset??0)+(a.byteOffset??0);
  assert(!a.sparse&&!a.normalized&&v.buffer===0);
  return {type:a.type,count:a.count,read(i){
    assert(i>=0&&i<a.count);
    const pos=start+i*stride;
    if(a.type==='SCALAR'){
      assert([5125,5123].includes(a.componentType));
      return a.componentType===5125?source.readUInt32LE(pos):source.readUInt16LE(pos);
    }
    assert.equal(a.componentType,5126);
    return Array.from({length:width},(_,k)=>source.readFloatLE(pos+k*4));
  }};
}
function append(values,type,position){
  const width=size[type], data=Buffer.alloc(values.length*4),
    min=Array(width).fill(Infinity),max=Array(width).fill(-Infinity);
  assert(values.length&&values.length%width===0);
  for(let k=0;k<values.length;k++){
    const x=Math.fround(values[k]),axis=k%width;
    assert(Number.isFinite(x));data.writeFloatLE(x,k*4);
    if(position){min[axis]=Math.min(min[axis],x);max[axis]=Math.max(max[axis],x);}
  }
  if(position)min.forEach((m,k)=>{bounds.min[k]=Math.min(bounds.min[k],m);bounds.max[k]=Math.max(bounds.max[k],max[k]);});
  const view=result.bufferViews.length,id=result.accessors.length;
  result.bufferViews.push({buffer:0,byteOffset:offset,byteLength:data.length,target:34962});
  result.accessors.push({bufferView:view,componentType:5126,count:values.length/width,type,...(position?{min,max}:{})});
  chunks.push(data);offset+=data.length;
  return id;
}
function primitive(material,attrs){
  const materialId=result.materials.length;
  result.materials.push(material);
  result.meshes[0].primitives.push({material:materialId,attributes:Object.fromEntries(Object.entries(attrs)
    .map(([k,a])=>[k,append(a.values,a.type,k==='POSITION')]))});
}

// Keep all existing triangles and vertex attributes except the four verified
// outside lower ochre triangles that the opaque new facing genuinely replaces.
// The original gable plane serves as solid blind-window backing unchanged.
for(const p of doc.meshes[0].primitives){
  assert(p.mode===undefined||p.mode===4);
  const mat=doc.materials[p.material],decoded=Object.fromEntries(Object.entries(p.attributes).map(([k,id])=>[k,accessor(id)])),
    attrs=Object.fromEntries(Object.entries(decoded).map(([k,a])=>[k,{type:a.type,values:[]}])) ,indices=p.indices===undefined?null:accessor(p.indices),
    count=indices?.count??decoded.POSITION.count;
  assert(count%3===0);
  for(let t=0;t<count;t+=3){
    const ids=[t,t+1,t+2].map(k=>indices?indices.read(k):k);
    const pt=ids.map(i=>decoded.POSITION.read(i));inputTriangles++;
    if(mat.name==='ochre'&&pt.every(([x,y,z])=>x>=-.001&&x<=27.001&&y>=-.001&&y<=3.201&&Math.abs(z-13.1)<.001)){
      removedLower++;continue;
    }
    for(const [k,a] of Object.entries(decoded))for(const v of ids)attrs[k].values.push(...a.read(v));
    retainedTriangles++;
  }
  if(attrs.POSITION.values.length)primitive(mat,attrs);
}
assert.equal(inputTriangles,6592);
assert.equal(removedLower,4);

const colours={
  infill:[.57,.435,.274,1], gableLime:[.68,.555,.376,1], oak:[.212,.119,.056,1], oakEnd:[.126,.079,.043,1],
  mortar:[.23,.225,.182,1], riverStoneA:[.355,.318,.248,1],riverStoneB:[.405,.358,.278,1],
  riverStoneC:[.315,.292,.235,1], blindReveal:[.091,.065,.042,1], shutterPaint:[.16,.221,.185,1], iron:[.084,.086,.071,1]
};
const mesh=new Map();
function triangle(mat,a,b,c){
  const u=b.map((v,i)=>v-a[i]),v=c.map((v,i)=>v-a[i]),
    n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]], l=Math.hypot(...n);
  if(l<.0000001)return;
  const k=n.map(Math.abs).indexOf(Math.max(...n.map(Math.abs))),axes=[[2,1],[0,2],[0,1]][k];
  if(!mesh.has(mat))mesh.set(mat,{POSITION:{type:'VEC3',values:[]},NORMAL:{type:'VEC3',values:[]},TEXCOORD_0:{type:'VEC2',values:[]}});
  const g=mesh.get(mat);createdTriangles++;
  for(const p of [a,b,c]){g.POSITION.values.push(...p);g.NORMAL.values.push(...n.map(d=>d/l));g.TEXCOORD_0.values.push(p[axes[0]],p[axes[1]]);}
}
function quad(m,a,b,c,d){triangle(m,a,b,c);triangle(m,a,c,d);}
function face(m,x0,y0,x1,y1,z){quad(m,[x0,y0,z],[x1,y0,z],[x1,y1,z],[x0,y1,z]);}
// Solid bevel/board volume, CCW outside. No unseen back faces against the wall.
function extrude(m,poly,z0,z1,caps=true){
  const [a,...others]=poly;
  if(caps)for(let i=0;i+1<others.length;i++)triangle(m,[...a,z1],[...others[i],z1],[...others[i+1],z1]);
  for(let i=0;i<poly.length;i++){
    const p=poly[i],q=poly[(i+1)%poly.length];quad(m,[...p,z0],[...q,z0],[...q,z1],[...p,z1]);
  }
}
function block(m,x0,y0,x1,y1,z0,z1){extrude(m,[[x0,y0],[x1,y0],[x1,y1],[x0,y1]],z0,z1);}
function beam(m,ax,ay,bx,by,w,z0,z1){
  const l=Math.hypot(bx-ax,by-ay),dx=-(by-ay)/l*w*.5,dy=(bx-ax)/l*w*.5;
  extrude(m,[[ax+dx,ay+dy],[ax-dx,ay-dy],[bx-dx,by-dy],[bx+dx,by+dy]],z0,z1);
}
const gs=design.groundFloor;
face('infill',0,0,27,3.2,13.134);
block('mortar',0,0,27,.705,13.128,13.136);
let y=.014;
for(const [course,height] of gs.plinthCourseHeights.entries()){
  let x=0,index=0;
  while(x<26.98){
    const w=index===0&&course%2===1?.33:.61+((index*11+course*5)%9)*.061;
    const next=27-x-w<.28?27:(x+w);
    const t=((course*9+index*13)%5)*.002,k=index%3;
    const m=['riverStoneA','riverStoneB','riverStoneC'][(index*7+course)%3];
    const a=x+.011,b=next-.011,lo=y+.010,hi=y+height-.011,bevel=.037;
    extrude(m,[[a,lo+bevel+k*.007],[a+bevel,lo],[b-bevel,lo],[b,lo+bevel],
      [b,hi-bevel],[b-bevel,hi],[a+.029,hi],[a,hi-bevel]],13.135,13.141+t);
    x=next;index++;
  }
  y+=height;
}
block('riverStoneB',0,.668,27,.733,13.136,13.150);
block('oakEnd',0,.733,27,.811,13.134,13.148);
block('oak',0,2.96,27,3.2,13.13,13.149);
for(const [i,x] of gs.bayEdges.entries()){
  const x0=Math.max(0,x-.103),x1=Math.min(27,x+.103);
  block('oak',x0,.809,x1,2.96,13.131,13.149);
  if(i<gs.bayEdges.length-1&&gs.cornerBraceBays.includes(i)){
    const b=gs.bayEdges[i+1];
    beam('oak',x+.13,1.87,x+1.14,2.93,.125,13.135,13.1495);
    beam('oak',b-.13,1.87,b-1.14,2.93,.125,13.135,13.1495);
  }
}
assert(mesh.get('mortar').POSITION.values.filter((_,i)=>i%3===2).every(z=>z<=gs.lowerProjectionLimit));
for(const data of mesh.values())assert(data.POSITION.values.filter((_,i)=>i%3===2).every(z=>z<=gs.lowerProjectionLimit));

const g=design.upperGable, [u0,u1,apex]=g.roofOutline;
const left=x=>u0[1]+(x-u0[0])*(apex[1]-u0[1])/(apex[0]-u0[0]);
const right=x=>u1[1]+(u1[0]-x)*(apex[1]-u1[1])/(u1[0]-apex[0]);
const roofAt=x=>Math.min(left(x),right(x));
const openings=g.windows.map(w=>({...w,x0:w.x-w.width*.5,x1:w.x+w.width*.5}));
const cuts=(x)=>[...new Set(x)].sort((a,b)=>a-b);
const xs=cuts([u0[0],apex[0],u1[0],...openings.flatMap(w=>[w.x0,w.x1])]);
const ys=cuts([u0[1],apex[1],...openings.flatMap(w=>[w.bottom,w.top])]);
// Clip the outer gable face along its original roof rake. Real window voids
// exist only in this new layer, and never cut the source backing or collider.
function clip(poly,evalFn){
  const out=[];
  for(let i=0;i<poly.length;i++){
    const p=poly[i],q=poly[(i+1)%poly.length],a=evalFn(p),b=evalFn(q);
    if(a>=-1e-8)out.push(p);
    if((a<0)!==(b<0))out.push(p.map((n,k)=>n+(q[k]-n)*a/(a-b)));
  }
  return out;
}
for(let i=1;i<xs.length;i++)for(let j=1;j<ys.length;j++){
  const [x0,x1,y0,y1]=[xs[i-1],xs[i],ys[j-1],ys[j]],x=(x0+x1)*.5,y=(y0+y1)*.5;
  if(openings.some(w=>x>w.x0&&x<w.x1&&y>w.bottom&&y<w.top))continue;
  const poly=clip(clip([[x0,y0],[x1,y0],[x1,y1],[x0,y1]],([x,y])=>left(x)-y),([x,y])=>right(x)-y);
  for(let n=1;n+1<poly.length;n++)triangle('gableLime',...[poly[0],poly[n],poly[n+1]].map(p=>[...p,g.plasterLocalZ]));
}
beam('oak',u0[0]+.19,3.81,apex[0],apex[1]-.085,.126,13.196,13.324);
beam('oak',apex[0],apex[1]-.085,u1[0]-.19,3.81,.126,13.196,13.324);
block('oak',u0[0]+.13,3.594,u1[0]-.13,3.81,13.188,13.324);
for(const x of [4.44,10.22,16.68,22.66])block('oak',x-.077,3.805,x+.077,roofAt(x)-.10,13.198,13.324);
for(const w of openings){
  const {x0,x1,bottom:a,top:b}=w,zBack=g.backingLocalZ+.005,zFront=g.plasterLocalZ;
  assert(roofAt(x0)>b+.08&&roofAt(x1)>b+.08);
  // Closed backing and four inward-facing reveals; their normals receive light
  // independently of the face. The raised stone drip ledge throws real shade.
  face('blindReveal',x0,a,x1,b,zBack);
  quad('oakEnd',[x0,a,zBack],[x0,a,zFront],[x0,b,zFront],[x0,b,zBack]);
  quad('oakEnd',[x1,a,zFront],[x1,a,zBack],[x1,b,zBack],[x1,b,zFront]);
  quad('riverStoneA',[x0,a,zFront],[x0,a,zBack],[x1,a,zBack],[x1,a,zFront]);
  quad('oakEnd',[x0,b,zBack],[x0,b,zFront],[x1,b,zFront],[x1,b,zBack]);
  block('riverStoneB',x0-.065,a-.075,x1+.065,a+.012,zFront-.044,zFront+.037);
  block('oak',x0-.05,b-.014,x1+.05,b+.043,zFront-.027,zFront+.016);
  for(const x of [x0,x1-.047])block('oak',x,a,x+.047,b,zFront-.035,zFront+.008);
  const span=(x1-x0-.132)/6;
  for(let i=0;i<6;i++){
    const p=x0+.066+i*span+(i>2?.010:0);
    block(w.slatted?'shutterPaint':'oak',p,a+.045,p+span-.015,b-.048,zBack+.003,g.shutterFrontLocalZ+(i%3)*.002);
  }
  for(const y of [a+.196,b-.22]){
    block('oakEnd',x0+.073,y,x1-.072,y+.04,g.shutterFrontLocalZ-.006,g.shutterFrontLocalZ+.013);
    for(const x of [x0+.073,x1-.172])block('iron',x,y+.007,x+.092,y+.026,g.shutterFrontLocalZ+.012,g.shutterFrontLocalZ+.019);
  }
}
for(const [name,attrs] of mesh){
  assert(colours[name]);
  primitive({name:`inn-south-${name}`,doubleSided:false,
    pbrMetallicRoughness:{baseColorFactor:colours[name],metallicFactor:name==='iron'?.24:0,roughnessFactor:.88}},attrs);
}
assert(createdTriangles<=3000 && result.materials.length<=19);
assert(result.meshes[0].primitives.every(p=>p.indices===undefined));
const binary=Buffer.concat(chunks);result.buffers[0].byteLength=binary.length;
// A GLB chunk is padded in bytes, not UTF-16 code units. Keep the non-ASCII
// generator value so the archived failure remains an effective regression.
const jsonUtf8=Buffer.from(JSON.stringify(result),'utf8'),
  body=Buffer.concat([jsonUtf8,Buffer.alloc((4-(jsonUtf8.length%4))%4,0x20)]),
  header=Buffer.alloc(20),binHeader=Buffer.alloc(8);
assert.equal(body.length%4,0,'GLB JSON chunk byte length');
assert.equal(binary.length%4,0,'GLB BIN chunk byte length');
header.writeUInt32LE(0x46546c67);header.writeUInt32LE(2,4);header.writeUInt32LE(28+body.length+binary.length,8);
header.writeUInt32LE(body.length,12);header.writeUInt32LE(0x4e4f534a,16);
binHeader.writeUInt32LE(binary.length);binHeader.writeUInt32LE(0x004e4942,4);
const glb=Buffer.concat([header,body,binHeader,binary]), glbName='inn-architecture-south-r1.glb';
assert(glb.length<1024*1024);
writeFileSync(path(glbName),glb);
const asset={...before,path:prefix+glbName,sha256:sha(glb),localBounds:bounds};
const candidate={...binding,assets:binding.assets.map(a=>a.id===before.id?asset:a),
  candidateOnly:{designSha256:sha(read('./south-elevation.authoring.json')),baselineBindingSha256:baseline.bindingSha256,
    baselineArchitectureSha256:baseline.architectureSha256,sourceProof:baseline.playerFrame,runtimeVerified:false},
  status:'offline_candidate_not_runtime_verified'};
assert.deepEqual(candidate.colliders,binding.colliders);
assert.deepEqual(candidate.services,binding.services);
assert.deepEqual(candidate.door,binding.door);
const encoded=JSON.stringify(candidate,null,2)+'\n';
writeFileSync(path('binding.candidate.v1.json'),encoded);
const summary={status:candidate.status,asset,bindingSha256:sha(encoded),architectureBytes:glb.length,
  previousBytes:source.length,previousTriangles:inputTriangles,retainedTriangles,removedLower,createdTriangles,
  totalTriangles:retainedTriangles+createdTriangles,materials:result.materials.length,
  uriOrTextureCount:0,nonIndexed:true,exteriorOnly:true,retainedOriginalGableBacking:true,
  blindRevealsMeters:g.plasterLocalZ-g.backingLocalZ,shutterRecessMeters:g.plasterLocalZ-g.shutterFrontLocalZ,
  frontEdges:{oldWall:13.1,oldOuterTimber:13.1275,accessibleNew:gs.lowerProjectionLimit,upperCandidateZ:13.349},
  preserved:['door','colliders','service anchors','all untargeted triangles & attributes','floor batch','equipment batch']};
writeFileSync(path('authoring-check.json'),JSON.stringify(summary,null,2)+'\n');
console.log(JSON.stringify(summary));
