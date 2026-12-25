// Greenfall authoring only. Reads the pinned R4 facade and cue; never modifies either or registers an asset.
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {existsSync,readFileSync,writeFileSync} from 'node:fs';

const here=(p)=>new URL(p,import.meta.url), project=p=>here(`../../../../../../${p}`);
const assetRoot='Res/IsekaiSandbox/GreenfallDoubleBridge/';
const bindingPath=assetRoot+'whole-town-north-valley-r4.binding.json';
const assetPath=assetRoot+'Interiors/inn/WestSignR2/inn-wall-tankard-r2.glb';
const read=p=>readFileSync(project(p)),sha=b=>createHash('sha256').update(b).digest('hex');
const bindingBytes=read(bindingPath),binding=JSON.parse(bindingBytes);
const old=binding.instances.find(a=>a.id==='inn-west-tankard-r1');
const facade=binding.instances.find(a=>a.id==='inn-batch-architecture');
const pier=binding.hulls.find(a=>a.id==='inn-vertical-part-24');
const door=binding.interiorReplacements.find(a=>a.buildingId==='inn').door;
assert(old&&facade&&pier&&door && old.yaw===0 && facade.yaw===0 && pier.yaw===0 && !pier.ground);
assert.deepEqual(door.outward,[-1,0,0]);
const oldAsset=binding.assets[old.asset],facadeAsset=binding.assets[facade.asset];
assert(oldAsset.path.endsWith('/WestApronR1/inn-west-tankard-r1.glb'));
const oldBytes=read(oldAsset.path),facadeBytes=read(facadeAsset.path);
assert.equal(sha(oldBytes),oldAsset.sha);assert.equal(sha(facadeBytes),facadeAsset.sha);

function readGlb(bytes){
  assert.equal(bytes.toString('ascii',0,4),'glTF');assert.equal(bytes.readUInt32LE(4),2);
  assert.equal(bytes.readUInt32LE(8),bytes.length);assert.equal(bytes.toString('ascii',16,20),'JSON');
  const jend=20+bytes.readUInt32LE(12), model=JSON.parse(bytes.subarray(20,jend)), bin=bytes.subarray(jend+8);
  assert.equal(bytes.toString('ascii',jend+4,jend+8),'BIN\0');assert.equal(bin.length,bytes.readUInt32LE(jend));
  assert.equal(model.nodes.length,1);assert.equal(model.meshes.length,1);
  assert.deepEqual(model.nodes[0],{mesh:0});
  const channels=[undefined,1,2,3],defs={SCALAR:1,VEC2:2,VEC3:3};
  function load(id){
    const a=model.accessors[id],v=model.bufferViews[a.bufferView],count=defs[a.type],width=({5126:4,5125:4,5123:2,5121:1})[a.componentType];
    assert(channels[count]&&width&&!a.sparse&&v.buffer===0);
    const get=({5126:'readFloatLE',5125:'readUInt32LE',5123:'readUInt16LE',5121:'readUInt8'})[a.componentType];
    const start=(v.byteOffset??0)+(a.byteOffset??0),stride=v.byteStride??width*count;
    return Array.from({length:a.count},(_,i)=>Array.from({length:count},(_,k)=>bin[get](start+i*stride+k*width)));
  }
  function triangles(p,fn){
    assert((p.mode??4)===4);
    const coords=load(p.attributes.POSITION), uv=p.attributes.TEXCOORD_0===undefined?undefined:load(p.attributes.TEXCOORD_0);
    const indices=p.indices===undefined?coords.map((_,i)=>i):load(p.indices).map(row=>row[0]);
    assert(indices.length%3===0);
    for(let i=0;i<indices.length;i+=3){const ids=indices.slice(i,i+3);fn(ids.map(k=>coords[k]),uv&&ids.map(k=>uv[k]));}
  }
  return {model,triangles};
}
const source=readGlb(oldBytes),builtPier=readGlb(facadeBytes);

const origin=[517.37,3.47,.97], tangent=[Math.sqrt(3)/2,0,-.5], normal=[.5,0,Math.sqrt(3)/2];
const yAnchor=3.72,wallX=pier.at[0]-pier.size[0]/2,zOnAxis=x=>origin[2]+(x-origin[0])*tangent[2]/tangent[0];
const zAnchor=zOnAxis(wallX),anchor=[wallX,yAnchor,zAnchor];
const plateHalf=[.037,.077,.050];
const xminWall=pier.at.map((v,i)=>v-pier.size[i]/2),xmaxWall=pier.at.map((v,i)=>v+pier.size[i]/2);
assert.deepEqual(pier.at.map((_,i)=>xmaxWall[i]>xminWall[i]),[true,true,true]);
assert(yAnchor-plateHalf[1]>xminWall[1]&&yAnchor+plateHalf[1]<xmaxWall[1]);
assert(zAnchor-plateHalf[2]>xminWall[2]&&zAnchor+plateHalf[2]<xmaxWall[2]);

function pointOnFacade(y,z,pts){
  const [a,b,c]=pts.map(p=>p.map((v,i)=>v+facade.at[i]));
  const uy=b[1]-a[1],uz=b[2]-a[2],vy=c[1]-a[1],vz=c[2]-a[2],wy=y-a[1],wz=z-a[2];
  const det=uy*vz-uz*vy;
  if(Math.abs(det)<1e-10)return undefined;
  const u=(wy*vz-wz*vy)/det,v=(wz*uy-wy*uz)/det;
  if(u< -1e-8||v< -1e-8||u+v>1+1e-8)return undefined;
  return a[0]+u*(b[0]-a[0])+v*(c[0]-a[0]);
}
const bracketSamples=[];
for(const dy of [-.077,0,.077])for(const dz of [-.050,0,.050])bracketSamples.push({y:yAnchor+dy,z:zAnchor+dz,hits:[]});
for(const p of builtPier.model.meshes[0].primitives)builtPier.triangles(p,pts=>{
  for(const s of bracketSamples){const hit=pointOnFacade(s.y,s.z,pts);if(Number.isFinite(hit)&&Math.abs(hit-wallX)<.24)s.hits.push(hit);}
});
const wallContacts=bracketSamples.map(s=>{
  assert(s.hits.length,`No exported facade at y=${s.y}, z=${s.z}`);
  return [s.y,s.z,Math.min(...s.hits)];
});
assert(wallContacts.every(p=>Math.abs(p[2]-wallX)<plateHalf[0]-.002),JSON.stringify(wallContacts));

const plus=(a,b)=>a.map((v,i)=>v+b[i]), sub=(a,b)=>a.map((v,i)=>v-b[i]);
const toLocal=(p)=>sub(p,origin);
const inBoard=([u,v,w])=>[u*tangent[0]+w*normal[0],v,u*tangent[2]+w*normal[2]];
const group=new Map();
function push(mat,[a,b,c],uv){
  const u=sub(b,a),v=sub(c,a),n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]],l=Math.hypot(...n);
  assert(l>1e-10,`Degenerate triangle in ${mat}`);
  const normal=n.map(x=>x/l),s=group.get(mat)??{p:[],n:[],uv:[]};
  const minor=Math.abs(normal[0])>=Math.max(Math.abs(normal[1]),Math.abs(normal[2]))?[2,1]:Math.abs(normal[1])>Math.abs(normal[2])?[0,2]:[0,1];
  [a,b,c].forEach((p,i)=>{s.p.push(...p);s.n.push(...normal);s.uv.push(...(uv?.[i]??minor.map(k=>p[k])));});
  group.set(mat,s);
}
function prism(mat,poly,depthMin,depthMax,map){
  function t(p){push(mat,p.map(map));}
  const a=xy=>[...xy,depthMin],b=xy=>[...xy,depthMax];
  for(let i=1;i+1<poly.length;i++){
    t([b(poly[0]),b(poly[i]),b(poly[i+1])]);t([a(poly[0]),a(poly[i+1]),a(poly[i])]);
  }
  for(let i=0;i<poly.length;i++){
    const p=poly[i],q=poly[(i+1)%poly.length];
    t([a(p),a(q),b(q)]);t([a(p),b(q),b(p)]);
  }
}
const outline=(x,y,b)=>[[-x,-y+b],[-x+b,-y],[x-b,-y],[x,-y+b],[x,y-b],[x-b,y],[-x+b,y],[-x,y-b]];
prism('stainedOak',outline(.26,.16,.036),-.029,.029,inBoard);
const glyphMaterials=new Set(['signField','signCut','signShade']);
const restored={};
for(const p of source.model.meshes[0].primitives){
  const name=source.model.materials[p.material].name;
  if(!glyphMaterials.has(name))continue;
  source.triangles(p,(tr,uv)=>{
    assert(tr.every(([x,y,z])=>x>=.07-1e-7&&x<=.75+1e-7&&y>=1.89-1e-7&&y<=2.35+1e-7&&Math.abs(z)>=.042999));
    push(name,tr.map(([x,y,z])=>inBoard([(x-.41)*(.236/.312),(y-2.12)*(.136/.202),z*.65])),uv);
    restored[name]=(restored[name]??0)+1;
  });
}
assert(Object.keys(restored).length===glyphMaterials.size);

function worldBox(mat,[x,y,z],[dx,dy,dz]){
  prism(mat,[[x-dx,y-dy],[x+dx,y-dy],[x+dx,y+dy],[x-dx,y+dy]],z-dz,z+dz,toLocal);
}
worldBox('iron',anchor,plateHalf);
for(const y of [3.666,3.774])worldBox('oakEnd',[wallX-.039,y,zAnchor],[.009,.013,.014]);
const arm=[-0.283,(wallX-origin[0])/tangent[0]+.008];
prism('stainedOak',[[arm[0],.225],[arm[1],.225],[arm[1],.276],[arm[0],.276]],-.028,.028,inBoard);
// Two short continuous iron straps; the only low geometry belongs to the sign face.
for(const x of [-.164,.164])prism('iron',[[x-.013,.154],[x+.013,.154],[x+.013,.237],[x-.013,.237]],-.022,.022,inBoard);

function encode(){
  const m={asset:{version:'2.0',generator:'Isekai Greenfall west inn wall tankard'},scene:0,scenes:[{nodes:[0]}],nodes:[{mesh:0}],
    meshes:[{primitives:[]}],materials:[],buffers:[{byteLength:0}],bufferViews:[],accessors:[]};
  const bin=[],min=[Infinity,Infinity,Infinity],max=[-Infinity,-Infinity,-Infinity]; let size=0,count=0;
  function channel(a,d,position){
    const id=m.accessors.length,view=m.bufferViews.length,b=Buffer.alloc(a.length*4);
    assert(a.length%d===0);
    const A={bufferView:view,componentType:5126,type:`VEC${d}`,count:a.length/d};
    a.forEach((v,i)=>b.writeFloatLE(v,i*4));
    if(position){
      A.min=[Infinity,Infinity,Infinity];A.max=[-Infinity,-Infinity,-Infinity];
      for(let i=0;i<a.length;i++){const k=i%3,v=b.readFloatLE(i*4);A.min[k]=Math.min(A.min[k],v);A.max[k]=Math.max(A.max[k],v);}
      for(let k=0;k<3;k++){min[k]=Math.min(min[k],A.min[k]);max[k]=Math.max(max[k],A.max[k]);}
      count+=A.count/3;
    }
    m.accessors.push(A);m.bufferViews.push({buffer:0,byteOffset:size,byteLength:b.length,target:34962});size+=b.length;bin.push(b);return id;
  }
  for(const [name,a] of group){
    const mat=source.model.materials.find(m=>m.name===name);assert(mat);
    m.meshes[0].primitives.push({material:m.materials.length,attributes:{POSITION:channel(a.p,3,true),NORMAL:channel(a.n,3,false),TEXCOORD_0:channel(a.uv,2,false)}});
    m.materials.push(mat);
  }
  m.buffers[0].byteLength=size;
  const str=Buffer.from(JSON.stringify(m)),json=Buffer.concat([str,Buffer.alloc((4-str.length%4)%4,32)]), ga=Buffer.alloc(20),gb=Buffer.alloc(8);
  ga.write('glTF');ga.writeUInt32LE(2,4);ga.writeUInt32LE(28+json.length+size,8);ga.writeUInt32LE(json.length,12);ga.write('JSON',16);
  gb.writeUInt32LE(size);gb.write('BIN\0',4);
  return {data:Buffer.concat([ga,json,gb,...bin]),min,max,count};
}
const {data,min,max,count}=encode(),reloaded=readGlb(data);
assert(count<=450&&data.length<64*1024);
const limits={min:plus(min,origin),max:plus(max,origin)}, doorOpening={
  zMin:door.at[2]-door.width*.5,zMax:door.at[2]+door.width*.5,yMin:door.at[1],yMax:door.at[1]+door.height};
assert(limits.min[1]>doorOpening.yMax+.18 && limits.min[2]>doorOpening.zMax+.22);
assert(wallX-limits.min[0]<.82&&limits.max[0]>wallX+.02&&limits.max[0]<wallX+.04);
let verifiedTriangles=0;
for(const part of reloaded.model.meshes[0].primitives)reloaded.triangles(part,b=>{
  for(const v of b)assert(v.every((x,i)=>Number.isFinite(x)&&x>=min[i]&&x<=max[i]));
  verifiedTriangles++;
});
assert.equal(verifiedTriangles,count);
const report={schema:'isekai.greenfall.inn_west_wall_cue.v1',status:'offline_candidate_not_mounted',sourceBinding:{path:bindingPath,sha256:sha(bindingBytes)},
  sourceCue:{id:old.id,path:oldAsset.path,sha256:oldAsset.sha},sourceFacade:{id:facade.id,path:facadeAsset.path,sha256:facadeAsset.sha},
  replacesExactlyInstanceId:old.id,asset:{path:assetPath,sha:sha(data),min,max},instance:{id:'inn-west-wall-tankard-r2',at:origin,yaw:0,repairBit:0},
  worldBounds:limits,plateAnchor:anchor,pier,door,doorOpening,facadeContacts:wallContacts,
  separationMeters:{openingAbove:limits.min[1]-doorOpening.yMax,openingNorthOf:limits.min[2]-doorOpening.zMax,wallWestProjection:wallX-limits.min[0]},
  panel:{position:origin,tangent,normal,width:.52,height:.32,woodThickness:.058,retainedGlyphTrianglesByMaterial:restored},
  bytes:data.length,triangles:count,noGroundPost:true,collisionChange:false,existingR4Changed:false,independentCandidateRuntimeVerified:false};
const files={'inn-wall-tankard-r2.glb':data,'wall-tankard.check.json':Buffer.from(JSON.stringify(report,null,2)+'\n')};
assert.equal(sha(read(bindingPath)),sha(bindingBytes));assert.equal(sha(read(oldAsset.path)),oldAsset.sha);assert.equal(sha(read(facadeAsset.path)),facadeAsset.sha);
if(process.argv.includes('--build')){
  for(const p of Object.keys(files))assert(!existsSync(here(p)),`${p} already exists; refuse to overwrite`);
  for(const [p,b] of Object.entries(files))writeFileSync(here(p),b,{flag:'wx'});
}else for(const [p,b] of Object.entries(files))assert.equal(sha(readFileSync(here(p))),sha(b),p);
console.log(JSON.stringify(report));
