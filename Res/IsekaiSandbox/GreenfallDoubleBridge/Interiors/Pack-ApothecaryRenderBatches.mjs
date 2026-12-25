// Offline project mesh consolidation. Existing GLBs and their layout remain
// untouched and individually reproducible. No native collision role, entity
// anchor, handoff rule or Runtime result is changed by renderer batching.
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs';
import {createHash} from 'node:crypto';
import {resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
const root=fileURLToPath(new URL('../../../..',import.meta.url));
const building=process.argv[2]??'apothecary';
assert(['apothecary','inn'].includes(building),'unsupported interior');
const dir='Res/IsekaiSandbox/GreenfallDoubleBridge/Interiors/'+building+'/';
const sourceFile=dir+'binding.json';
const read=p=>readFileSync(resolve(root,p));
const hash=b=>createHash('sha256').update(b).digest('hex');
const base=JSON.parse(read(sourceFile));
assert.equal(base.assets.length,building==='inn'?15:30);
const groups={floor:[],architecture:[],equipment:[]};
for(const row of base.assets){
  if(building==='inn'&&row.id==='inn-shell'){
    // The public hall floors are part of the original authored shell.
    // Split exactly the non-indexed below-finished-floor triangles from that
    // original GLB; keep every primitive and vertex mapped to one or the other.
    groups.floor.push({...row,shellPartition:'floor'});
    groups.architecture.push({...row,shellPartition:'above-floor'});
    continue;
  }
  let region='equipment';
  if(row.path.includes('architecture.floor.'))region='floor';
  else if(row.path.includes('architecture.')||row.id===building+'-shell')region='architecture';
  groups[region].push(row);
}
const outRoot=dir+'render-batches/';
mkdirSync(resolve(root,outRoot),{recursive:true});
const vecSize={SCALAR:1,VEC2:2,VEC3:3,VEC4:4};
const load=row=>{
  const f=read(row.path);assert.equal(hash(f),row.sha256);
  assert.equal(f.readUInt32LE(0),0x46546c67);
  assert.equal(f.readUInt32LE(4),2);
  assert.equal(f.readUInt32LE(8),f.length);
  const cut=20+f.readUInt32LE(12),doc=JSON.parse(f.subarray(20,cut).toString());
  assert(f.readUInt32LE(16)===0x4e4f534a&&f.readUInt32LE(cut+4)===0x004e4942&&f.readUInt32LE(cut)+cut+8===f.length);
  assert(doc.buffers.length===1&&!doc.buffers[0].uri&&!doc.images?.length&&!doc.textures?.length&&!doc.extensionsUsed?.length);
  assert(doc.meshes.length===1&&doc.nodes.length===1&&doc.nodes[0].mesh===0);
  for(const k of ['rotation','translation','scale','matrix','skin','children'])assert(!doc.nodes[0][k],row.id+'/'+k);
  assert.deepEqual(doc.scenes[doc.scene??0].nodes,[0]);
  return {doc,bin:f.subarray(cut+8)};
};
function userData(src,id,fn){
  const a=src.doc.accessors[id],view=src.doc.bufferViews[a.bufferView],n=vecSize[a.type];
  assert(!a.sparse&&!a.normalized&&n&&view.buffer===0);
  const size={5121:1,5123:2,5125:4,5126:4}[a.componentType];assert(size);
  const step=view.byteStride??n*size,o=(view.byteOffset??0)+(a.byteOffset??0);
  assert(a.count>0&&o+step*(a.count-1)+size*n<=(view.byteOffset??0)+view.byteLength);
  const reader={5121:'readUInt8',5123:'readUInt16LE',5125:'readUInt32LE',5126:'readFloatLE'}[a.componentType];
  for(let i=0;i<a.count;i++){
    const q=[];for(let k=0;k<n;k++)q.push(src.bin[reader](o+i*step+size*k));
    fn(q);
  }
  return a;
}
const anchor=base.door.at;
const batches=[],provenance=[];
for(const [key,rows] of Object.entries(groups)){
  assert(rows.length>0);
  const by=new Map(),original=[];
  let sourceTriangles=0,sourceVertices=0;
  for(const row of rows){
    const src=load(row),merging=[];
    const delta=row.worldPosition.map((v,i)=>v-anchor[i]);
    const c=Math.cos(row.yawRadians),s=Math.sin(row.yawRadians);
    const orient=q=>[q[0]*c+q[2]*s,q[1],-q[0]*s+q[2]*c];
    for(const [number,primitive] of src.doc.meshes[0].primitives.entries()){
      assert(primitive.mode===undefined||primitive.mode===4);
      assert(!primitive.targets&&!primitive.extensions);
      const attributes=Object.keys(primitive.attributes).sort();
      assert(attributes.includes('POSITION')&&attributes.includes('NORMAL'));
      const material=src.doc.materials[primitive.material??0];assert(material);
      assert(!JSON.stringify(material).includes('Texture'),'textured input needs its own resource remapper');
      const signature=JSON.stringify([material,attributes]);
      const slot=by.get(signature)??{material,attributes,data:Object.fromEntries(attributes.map(name=>[name,[]])),indices:[],vertices:0};
      const baseVertex=slot.vertices,baseIndex=slot.indices.length;
      const inputVertexCount=src.doc.accessors[primitive.attributes.POSITION].count;
      let selectedSourceTriangles=null;
      if(row.shellPartition){
        assert(primitive.indices===undefined&&inputVertexCount%3===0,'partitioning needs the existing non-indexed shell');
        const y=[];
        userData(src,primitive.attributes.POSITION,p=>y.push(p[1]));
        selectedSourceTriangles=Array.from({length:y.length/3},(_,i)=>
          y.slice(i*3,i*3+3).every(v=>v<=0.000001)===(row.shellPartition==='floor'));
        if(!selectedSourceTriangles.includes(true))continue;
      }
      const vertexCount=selectedSourceTriangles?selectedSourceTriangles.filter(Boolean).length*3:inputVertexCount;
      for(const name of attributes){
        const spec=src.doc.accessors[primitive.attributes[name]];
        assert(spec.componentType===5126&&spec.count===inputVertexCount);
        assert(['POSITION','NORMAL','TANGENT','COLOR_0','COLOR_1','TEXCOORD_0','TEXCOORD_1'].includes(name));
        let sourceVertex=0;
        userData(src,primitive.attributes[name],q=>{
          const index=sourceVertex++;
          if(selectedSourceTriangles&&!selectedSourceTriangles[Math.floor(index/3)])return;
          let value=q;
          if(name==='POSITION')value=orient(q).map((v,i)=>v+delta[i]);
          if(name==='NORMAL')value=orient(q);
          if(name==='TANGENT')value=[...orient(q),q[3]];
          assert(value.every(Number.isFinite));slot.data[name].push(...value.map(Math.fround));
        });
        assert(!slot[name]||slot[name]===spec.type);slot[name]=spec.type;
      }
      const addIndex=i=>{assert(Number.isInteger(i)&&i>=0&&i<vertexCount);slot.indices.push(baseVertex+i);};
      if(primitive.indices!==undefined)userData(src,primitive.indices,([i])=>addIndex(i));
      else for(let i=0;i<vertexCount;i++) addIndex(i);
      const indexCount=slot.indices.length-baseIndex;
      assert(indexCount%3===0);
      sourceTriangles+=indexCount/3;sourceVertices+=vertexCount;slot.vertices+=vertexCount;
      by.set(signature,slot);
      merging.push({sourcePrimitive:number,materialName:material.name??null,surfaceAttributes:attributes,
        outputPrimitive:[...by.keys()].indexOf(signature),firstVertex:baseVertex,vertexCount,firstIndex:baseIndex,indexCount,
        ...(selectedSourceTriangles?{selectedSourceTriangles:selectedSourceTriangles.flatMap((v,i)=>v?[i]:[])}:{})});
    }
    original.push({...row,primitives:merging});
  }
  const gltf={asset:{version:'2.0',generator:'Isekai preserved interior stream batching'},scene:0,scenes:[{nodes:[0]}],
    nodes:[{mesh:0}],meshes:[{primitives:[]}],materials:[],accessors:[],bufferViews:[],buffers:[{byteLength:0}]};
  const chunks=[],meshMin=[Infinity,Infinity,Infinity],meshMax=[-Infinity,-Infinity,-Infinity];let bytes=0;
  const add=(data,type,isIndex=false,limits={})=>{
    assert(data.length%vecSize[type]===0);
    const b=Buffer.alloc(data.length*4);
    data.forEach((v,i)=>b[isIndex?'writeUInt32LE':'writeFloatLE'](v,i*4));
    const bufferView=gltf.bufferViews.length;
    gltf.bufferViews.push({buffer:0,byteOffset:bytes,byteLength:b.length,target:isIndex?34963:34962});
    const accessor=gltf.accessors.length;
    gltf.accessors.push({bufferView,componentType:isIndex?5125:5126,count:data.length/vecSize[type],type,...limits});
    chunks.push(b);bytes+=b.length;return accessor;
  };
  let triangles=0,vertices=0;
  for(const slot of by.values()){
    const attributes={};for(const name of slot.attributes){
      const vals=slot.data[name],limits={};
      assert.equal(vals.length,slot.vertices*vecSize[slot[name]],name);
      if(name==='POSITION'){
        limits.min=[Infinity,Infinity,Infinity];limits.max=[-Infinity,-Infinity,-Infinity];
        for(let i=0;i<vals.length;i++){
          const a=i%3;limits.min[a]=Math.min(limits.min[a],vals[i]);limits.max[a]=Math.max(limits.max[a],vals[i]);
        }
        for(let i=0;i<3;i++){meshMin[i]=Math.min(meshMin[i],limits.min[i]);meshMax[i]=Math.max(meshMax[i],limits.max[i]);}
      }
      attributes[name]=add(vals,slot[name],false,limits);
    }
    const material=gltf.materials.push(slot.material)-1;
    gltf.meshes[0].primitives.push({attributes,indices:add(slot.indices,'SCALAR',true),material});
    triangles+=slot.indices.length/3;vertices+=slot.vertices;
  }
  assert.equal(sourceTriangles,triangles);assert.equal(sourceVertices,vertices);
  if(key==='floor')assert(meshMax[1]<.05&&meshMax[0]-meshMin[0]>5,'floor batch picked up non-flat geometry');
  gltf.buffers[0].byteLength=bytes;
  const json=JSON.stringify(gltf), j=Buffer.from(json.padEnd(Math.ceil(json.length/4)*4,' ')),bin=Buffer.concat(chunks);
  const header=Buffer.alloc(20),bh=Buffer.alloc(8);header.writeUInt32LE(0x46546c67);header.writeUInt32LE(2,4);
  header.writeUInt32LE(28+j.length+bin.length,8);header.writeUInt32LE(j.length,12);header.writeUInt32LE(0x4e4f534a,16);
  bh.writeUInt32LE(bin.length);bh.writeUInt32LE(0x004e4942,4);
  const output=Buffer.concat([header,j,bh,bin]),path=outRoot+key+'.glb';
  writeFileSync(resolve(root,path),output);
  batches.push({id:building+'-batch-'+key,path,sha256:hash(output),localBounds:{min:meshMin,max:meshMax},worldPosition:anchor,yawRadians:0});
  provenance.push({key,inputCount:rows.length,original,sourceTriangles,sourceVertices,outputTriangles:triangles,
    outputVertices:vertices,outputPrimitiveCount:gltf.meshes[0].primitives.length,outputPath:path,outputSha256:hash(output)});
}
if(building==='inn'){
  const parts=provenance.flatMap(g=>g.original.filter(r=>r.id==='inn-shell'));
  const source=load(base.assets.find(r=>r.id==='inn-shell')).doc.meshes[0].primitives;
  const counts=parts.flatMap(p=>p.primitives);
  const original=load(base.assets.find(r=>r.id==='inn-shell')).doc.accessors;
  for(let i=0;i<source.length;i++){
    const sourceTriangles=counts.filter(p=>p.sourcePrimitive===i).flatMap(p=>p.selectedSourceTriangles);
    assert.equal(new Set(sourceTriangles).size,sourceTriangles.length);
    assert.equal(sourceTriangles.length,original[source[i].attributes.POSITION].count/3);
  }
}
const receipt={schema:building==='apothecary'?'isekai.greenfall.apothecary_render_batch.v1':'isekai.greenfall.inn_render_batch.v1',status:'offline_candidate_not_runtime_verified',
  originalBinding:{path:sourceFile,sha256:hash(read(sourceFile))},preservesCollisionAndServiceAnchors:true,
  assets:provenance};
const provenancePath=outRoot+'editable-source-index.json';
const data=JSON.stringify(receipt,null,2)+'\n';writeFileSync(resolve(root,provenancePath),data);
const next={...base,assets:batches,renderBatchProvenance:{path:provenancePath,sha256:hash(data)}};
const b=JSON.stringify(next,null,2)+'\n';writeFileSync(resolve(root,dir+'binding-batched.v1.json'),b);
console.log(JSON.stringify({bindingSha256:hash(b),partGroups:provenance.map(x=>({id:x.key,from:x.inputCount,to:1,
  vertices:x.outputVertices,triangles:x.outputTriangles,materials:x.outputPrimitiveCount,sha256:x.outputSha256}))},null,2));
