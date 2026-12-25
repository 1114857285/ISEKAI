// Isekai's content publisher: stage existing, native RoomSketch output and
// make the explicitly authored project artwork. No SDK placement/validation,
// runtime physics simulation, scene edit, or acceptance is performed here.
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs';
import {resolve,basename} from 'node:path';
import {fileURLToPath} from 'node:url';

const root=fileURLToPath(new URL('../../../..',import.meta.url));
const prefix='Res/IsekaiSandbox/GreenfallDoubleBridge/Interiors/';
const docs='Docs/MapBriefs20261122/GreenfallMarketTown/';
const bytes=p=>readFileSync(resolve(root,p));
const json=p=>JSON.parse(bytes(p));
const sha=b=>createHash('sha256').update(b).digest('hex');
const pin=p=>({path:p,sha256:sha(bytes(p))});
const write=(p,b)=>writeFileSync(resolve(root,p),b);
const asJson=(p,v)=>write(p,`${JSON.stringify(v,null,2)}\n`);
const add=(a,b)=>a.map((v,i)=>v+b[i]);
const toWorld=(pose,p)=>add(pose.door,p);
const yawVector=(p,a)=>[p[0]*Math.cos(a)+p[2]*Math.sin(a),p[1],p[2]*Math.cos(a)-p[0]*Math.sin(a)];

const colours={linen:[.71,.59,.38],ochre:[.62,.45,.25],barn:[.36,.22,.12],herb:[.08,.25,.17],
  agedWood:[.27,.16,.085],darkWood:[.14,.078,.045],lightWood:[.46,.267,.12],redTile:[.39,.135,.083],
  darkSlate:[.14,.205,.235],oldRoof:[.25,.16,.12],stone:[.355,.31,.25],smithStone:[.39,.345,.30],
  darkIron:[.17,.18,.165],metal:[.32,.32,.29],clay:[.53,.24,.09],ceramic:[.76,.63,.42],paper:[.82,.63,.33],
  copper:[.43,.185,.079],fire:[.81,.26,.037],cloth:[.54,.38,.16],tonic:[.10,.41,.39],leaf:[.255,.40,.15],
  coal:[.054,.042,.036],wet:[.11,.23,.29],linenDark:[.42,.38,.27],black:[.079,.055,.038]};
class CraftMesh {
  constructor(){this.by=new Map();}
  triangle(mat,a,b,c){
    const q=b.map((v,i)=>v-a[i]),r=c.map((v,i)=>v-a[i]);
    const n=[q[1]*r[2]-q[2]*r[1],q[2]*r[0]-q[0]*r[2],q[0]*r[1]-q[1]*r[0]], l=Math.hypot(...n);
    if(l<1e-9)return;
    if(!this.by.has(mat))this.by.set(mat,{p:[],n:[],uv:[]});
    const dst=this.by.get(mat), normal=n.map(v=>v/l);
    const dominant=normal.map(Math.abs).indexOf(Math.max(...normal.map(Math.abs)));
    const axes=[[2,1],[0,2],[0,1]][dominant];
    for(const p of [a,b,c]){dst.p.push(...p);dst.n.push(...normal);dst.uv.push(p[axes[0]],p[axes[1]]);}
  }
  quad(mat,a,b,c,d){this.triangle(mat,a,b,c);this.triangle(mat,a,c,d);}
  box(mat,x,y,z,w,h,d){
    const a=[x-w/2,y,z-d/2], b=[x+w/2,y,z-d/2], c=[x+w/2,y,z+d/2], k=[x-w/2,y,z+d/2];
    const [aa,bb,cc,kk]=[a,b,c,k].map(p=>[p[0],y+h,p[2]]);
    this.quad(mat,a,b,c,k);this.quad(mat,aa,kk,cc,bb);
    this.quad(mat,a,aa,bb,b);this.quad(mat,b,bb,cc,c);this.quad(mat,c,cc,kk,k);this.quad(mat,k,kk,aa,a);
  }
  lathe(mat,x,y,z,rings,segments=12,flat=true){
    const pt=(r,h,i)=>[x+r*Math.cos(i*Math.PI*2/segments),y+h,z+r*Math.sin(i*Math.PI*2/segments)];
    for(let k=0;k+1<rings.length;k++) for(let i=0;i<segments;i++){
      const [r,h]=rings[k],[r2,h2]=rings[k+1];
      this.quad(mat,pt(r,h,i),pt(r2,h2,i),pt(r2,h2,i+1),pt(r,h,i+1));
    }
    if(flat){const [r,h]=rings.at(-1);for(let i=0;i<segments;i++)this.triangle(mat,[x,y+h,z],pt(r,h,i+1),pt(r,h,i));}
  }
  gable(p,mat,wall,{open=false}={}){
    const [xl,zl,xr,zr,ye,yr]=p,m=(xl+xr)/2,far=zl-.19,near=zr+.19;
    const a=[xl-.20,ye,far],b=[m,yr,far],c=[xr+.20,ye,far];
    const d=[xl-.20,ye,near],e=[m,yr,near],f=[xr+.20,ye,near];
    if(open){
      const stop=far+(near-far)*.47;
      this.quad(mat,a,b,[m,yr,stop],[a[0],ye,stop]);
      this.quad(mat,b,c,[c[0],ye,stop],[m,yr,stop]);
    }else{this.quad(mat,a,b,e,d);this.quad(mat,b,c,f,e);}
    this.triangle(wall,a,c,b);this.triangle(wall,d,e,f);
    for(let i=0;i<4;i++){
      const z=far+(near-far)*(i+.4)/3.6;
      this.box(wall,m,yr-.12,z,.11,.12,.105);
    }
  }
  glb(){
    const gltf={asset:{version:'2.0',generator:'Isekai Greenfall interior art'},scene:0,scenes:[{nodes:[0]}],nodes:[{mesh:0}],meshes:[{primitives:[]}],materials:[],accessors:[],bufferViews:[],buffers:[{byteLength:0}]};
    const allMin=[Infinity,Infinity,Infinity],allMax=[-Infinity,-Infinity,-Infinity];
    const chunks=[];let cursor=0;
    const buffer=(values,type,limits)=>{
      const b=Buffer.alloc(values.length*4);
      values.forEach((v,i)=>b.writeFloatLE(v,i*4));
      const view=gltf.bufferViews.length;gltf.bufferViews.push({buffer:0,byteOffset:cursor,byteLength:b.length,target:34962});
      const a=gltf.accessors.length;gltf.accessors.push({bufferView:view,componentType:5126,count:values.length/(type==='VEC3'?3:2),type,...limits});
      cursor+=b.length;chunks.push(b);return a;
    };
    for(const [name,{p,n,uv}] of this.by){
      assert(p.length%9===0 && n.length===p.length);
      const min=[Infinity,Infinity,Infinity],max=[-Infinity,-Infinity,-Infinity];
      for(let i=0;i<p.length;i++){const k=i%3,v=Math.fround(p[i]);min[k]=Math.min(min[k],v);max[k]=Math.max(max[k],v);}
      for(let k=0;k<3;k++){allMin[k]=Math.min(allMin[k],min[k]);allMax[k]=Math.max(allMax[k],max[k]);}
      const material=gltf.materials.length;
      gltf.materials.push({name,doubleSided:true,pbrMetallicRoughness:{baseColorFactor:[...colours[name],1],roughnessFactor:.84,metallicFactor:name==='metal'?.38:0}});
      gltf.meshes[0].primitives.push({attributes:{POSITION:buffer(p,'VEC3',{min,max}),NORMAL:buffer(n,'VEC3'),TEXCOORD_0:buffer(uv,'VEC2')},material});
    }
    const binary=Buffer.concat(chunks);gltf.buffers[0].byteLength=binary.length;
    const text=JSON.stringify(gltf), body=Buffer.from(text.padEnd(Math.ceil(text.length/4)*4,' '));
    const header=Buffer.alloc(20),binHeader=Buffer.alloc(8);
    header.writeUInt32LE(0x46546c67);header.writeUInt32LE(2,4);header.writeUInt32LE(28+body.length+binary.length,8);
    header.writeUInt32LE(body.length,12);header.writeUInt32LE(0x4e4f534a,16);
    binHeader.writeUInt32LE(binary.length);binHeader.writeUInt32LE(0x004e4942,4);
    return {bytes:Buffer.concat([header,body,binHeader,binary]),min:allMin,max:allMax};
  }
}

function artForFixture(g,{type,xz:[x,z],size:[w,d]}){
  const sx=w*.88,sz=d*.88;
  const b=(mat,dx,y,dz,ww,h,dd)=>g.box(mat,x+dx*sx,y,z+dz*sz,ww*sx,h,dd*sz);
  const jar=(mat,dx,y,dz,r=.12,h=.32)=>g.lathe(mat,x+dx*sx,y,z+dz*sz,[[r*.84,0],[r,.05],[r*.85,h*.72],[r*.51,h],[r*.58,h+.025]],10);
  const bench=(top=.84)=>{
    for(const xx of [-.42,.42])for(const zz of [-.39,.39])b('agedWood',xx,0,zz,.12,top,.12);
    b('darkWood',0,.30,0,.91,.09,.19);b('darkWood',0,top-.12,0,.94,.12,.85);b('lightWood',0,top,0,1,.095,1);
  };
  if(type==='mortar'){
    bench(.72);g.lathe('stone',x,.815,z,[[.27,0],[.345,.1],[.36,.24],[.29,.24],[.19,.06]],16,false);
    jar('agedWood',.03,.88,.07,.069,.36);jar('ceramic',.23,.82,-.33);jar('herb',-.25,.82,.3,.09,.21);
    b('paper',.22,.82,.31,.34,.034,.30);
  }else if(type==='cauldron'){
    b('smithStone',0,0,0,.95,.55,.92);b('coal',0,.55,0,.72,.025,.61);b('copper',0,.575,0,.78,.065,.74);
    g.lathe('copper',x,.64,z,[[.31,0],[.37,.09],[.405,.41],[.45,.45],[.415,.445],[.36,.35]],16,false);
    g.lathe('tonic',x,.995,z,[[.365,0],[.365,.024]],16);
    b('darkIron',0,1.11,.25,.18,.06,.17);
  }else if(type==='clarifier'){
    bench(.72);g.lathe('ceramic',x,.815,z-.2,[[.16,0],[.23,.11],[.25,.44],[.18,.60],[.19,.63]],12);
    g.lathe('cloth',x,1.37,z-.2,[[.10,0],[.27,.12],[.28,.15],[.22,.15],[.09,.02]],14,false);
    b('copper',0,1.02,-.02,.10,.065,.17);jar('tonic',0,.815,.11,.092,.21);jar('ceramic',.29,.815,.31,.13,.26);
  }else if(type==='herbbench'||type==='sort'||type==='vise'){
    bench(.74);b('paper',-.23,.835,0,.38,.023,.45);b('darkWood',.29,.835,.15,.36,.12,.53);
    if(type==='vise'){b('darkIron',.27,.84,.08,.22,.18,.54);b('metal',.31,.99,.37,.22,.075,.055);}
    if(type==='herbbench'){b('leaf',.25,.92,0,.22,.064,.47);jar('ceramic',-.29,.845,-.28,.085,.18);}
    if(type==='sort'){b('cloth',-.22,.849,.15,.29,.11,.25);b('clay',.32,.84,-.19,.3,.24,.23);}
  }else if(type==='bar'){
    b('agedWood',0,.06,0,.98,.90,.89);b('lightWood',0,.96,0,1, .096,1);
    for(let i=0;i<9;i++)b('darkWood',i*.1-.4,.105,.47,.045,.83,.06);
    for(let i=0;i<4;i++)jar(i%2?'ceramic':'clay',i*.19-.28,1.056,-.2,.105,.26);
  }else if(type==='pantry'||type==='retail'){
    b('darkWood',0,.07,-.46,.98,1.99,.08);for(const v of [-.45,.45])b('agedWood',v,0,0,.090,2.1,.98);
    for(let shelf=0;shelf<4;shelf++){
      const y=.15+shelf*.47;b('lightWood',0,y,0,1,.073,1);
      for(let i=0;i<4;i++)jar(['leaf','tonic','ceramic','clay'][(shelf+i)%4],i*.24-.35,y+.073,.07*(i%2-.5),Math.min(.115,w*.061),.19+.039*(i%3));
    }
  }else if(type==='refectory'){
    bench(.69);for(const s of [-1,1]){
      b('agedWood',0,.42,s*.67,.93,.09,.25);
      for(const xx of [-.36,.36])b('darkWood',xx,0,s*.67,.17,.42,.19);
    }
    for(const xx of [-.32,.31]){b('cloth',xx,.785,.12,.25,.028,.24);jar('clay',xx,.785,-.24,.10,.12);}
    jar('ceramic',0,.785,0,.17,.29);
  }else if(type==='hearth'||type==='forge'){
    for (const xx of [-.38,.38]) {
      b('smithStone',xx,.0,0,.23,1.38,.88);b('stone',xx,.0,.49,.34,.22,.31);
    }
    b('stone',0,0,.08,.93,.21,.93);b('black',0,.18,-.29,.70,.75,.28);
    b('smithStone',0,1.11,-.13,1,.28,.82);b('stone',0,1.38,-.27,.61,1.28,.63);
    b('coal',0,.213,.15,.58,.035,.41);
    if(type==='forge'){b('fire',0,.25,.16,.31,.05,.23);b('agedWood',.22,.58,.31,.41,.25,.42);}
  }else if(type==='grain'||type==='crates'){
    b('darkWood',0,.025,0,1,.11,1);for(let iz of [-.31,.03,.31])for(let ix of [-.25,.25]){
      if(type==='grain')g.lathe('cloth',x+ix*sx,.136,z+iz*sz,[[.225,0],[.28,.13],[.25,.48],[.13,.59],[.15,.63]],10);
      else{b('agedWood',ix,.136,iz,.40,.42,.30);b('lightWood',ix,.562,iz,.43,.055,.34);b('darkWood',ix,.265,iz+.16,.41,.07,.035);}
    }
  }else if(type==='anvil'){
    g.lathe('agedWood',x,0,z,[[.27,0],[.31,.08],[.27,.63],[.25,.68]],10);
    b('darkIron',0,.68,0,.74,.13,.72);b('darkIron',-.12,.81,0,.40,.15,.71);b('metal',0,.96,0,1,.065,.84);
  }else if(type==='quench'){
    b('agedWood',0,0,0,.98,.75,.96);b('wet',0,.752,0,.86,.04,.80);
    for(const s of [-1,1])b('lightWood',s*.46,.745,0,.10,.10,1);
  }else bench(.70);
}

const config=prefix+'service-authoring.v1.json';
const smithSalvagePath=prefix+'smith-salvage.authoring.v1.json';
const designPath=docs+'town-design.v1.json';
const authored=json(config).buildings;
const signed=json(designPath);
const one=process.argv[2];
assert(!one||authored[one],`unknown building ${one}`);
for(const [id,base] of Object.entries(authored)){
  if(one&&one!==id)continue;
  const smithSalvage=id==='smith'?json(smithSalvagePath):null;
  if(smithSalvage)assert.equal(smithSalvage.buildingId,id);
  const c=smithSalvage?{...base,services:[smithSalvage.service],unresolved:[]}:base;
  const out=prefix+id+'/',source=docs+c.dir+'/'+c.sketch,geometry=docs+c.dir+'/'+c.geometry;
  const house=signed.buildings.find(x=>x.id===id),sketch=json(source),g=json(geometry);
  assert(house?.interior&&g.valid===true&&g.runtimeVerified===false&&g.actorPlaytestAuthorized===false,id);
  assert.deepEqual(house.door.map((v,k)=>v+[394,-113][k]),[c.door[0],c.door[2]],id+' authored portal mismatch');
  mkdirSync(resolve(root,out),{recursive:true});
  const meshes=[], hulls=[], unresolved=[...c.unresolved??[]];
  const addAsset=(name,v,position=c.door,yaw=0)=>{
    const path=out+name+'.glb';write(path,v.bytes);meshes.push({id:id+'-'+name,path,sha256:sha(v.bytes),localBounds:{min:v.min,max:v.max},worldPosition:position,yawRadians:yaw});
  };
  const shell=new CraftMesh();
  const [wall,roof,timber]=c.palette;
  const jamb=g.parts.find(p=>p.partId===c.doorLintel)||g.parts.find(p=>p.semanticRole==='door_lintel'&&Math.hypot(p.position[0],p.position[2])<.12);
  assert(jamb,'approved outer lintel missing');
  const doorAxis=c.outward[0]!==0?2:0;
  const doorWidth=jamb.size[doorAxis], doorHeight=jamb.position[1]-jamb.size[1]*.5;
  const sourceFloor=sketch.rooms.find(r=>r.id===c.apron);
  assert(sourceFloor?.environment==='outdoor','source apron unclassified');
  for(const p of g.parts){
    if(p.semanticRole==='site_guard'||(p.roomId===c.apron&&p.semanticRole==='floor_slab'))continue;
    if(id==='merchant'&&(p.levelId==='l-merchant-loft'||p.semanticRole.startsWith('stair')||p.semanticRole.includes('landing')||p.semanticRole==='opening_guard')){continue;}
    // The native axis-aligned vertical report predates the decorated report's
    // explicit Euler & traversal fields. Only its finite native structural
    // BOX roles can be projected without those optional decorated fields.
    const rawVertical=!p.rotationEulerRadians;
    if(rawVertical)assert(p.relation==='derive_from_vertical_structure'&&
      ['floor_slab','roof_slab','room_wall','door_lintel'].includes(p.semanticRole),p.partId);
    const rotation=p.rotationEulerRadians??[0,0,0];
    const support=p.traversalRole??(rawVertical?(p.semanticRole==='floor_slab'?'support':'obstacle'):null);
    const [x,y,z]=p.position,[w,h,d]=p.size, yaw=rotation[1];
    if(p.mesh){
      const k=p.partId;
      const keep=(!k.startsWith('auto-')||c.nativeFurniture?.some(v=>k.endsWith('-'+v+'-1')))&&
        !(id==='apothecary'&&p.mesh.path.includes('utensil-rail'));
      if(!keep)continue;
      const mesh=docs+c.dir+'/'+c.meshDir+'/'+basename(p.mesh.path),content=bytes(mesh);
      assert.equal(sha(content),p.mesh.sha256,mesh);
      const dst=out+basename(mesh);write(dst,content);
      const min=p.mesh.boundsMin,max=p.mesh.boundsMax;
      const origin=p.position.map((v,i)=>v-yawVector(min.map((n,j)=>(n+max[j])*.5),yaw)[i]);
      assert(p.size.every((n,i)=>Math.abs(n-(max[i]-min[i]))<2e-5),'unexpected rescale '+k);
      meshes.push({id:id+'-'+k,path:dst,sha256:p.mesh.sha256,localBounds:{min,max},worldPosition:toWorld(c,origin),yawRadians:yaw});
    } else if(p.semanticRole!=='roof_slab'||!['merchant','repair-home'].includes(id)){
      assert(Math.abs(yaw)<.001&&Math.abs(rotation[0])+Math.abs(rotation[2])<.001,p.partId);
      if(p.semanticRole==='floor_slab'){
        shell.box('stone',x,y-h/2,z,w,Math.max(.025,h-.013),d);
        for(let i=0;i<Math.ceil(d/.285);i++){
          const row=d/Math.ceil(d/.285),zz=z-d/2+row*(i+.5);
          shell.box(i%6===0?'lightWood':timber,x,y+h/2-.025,zz,w,.025,row*.986);
        }
      }else{
        const nearDoor=Math.abs(x)<.14&&Math.abs(z)<2.5 || Math.abs(z)<.14&&Math.abs(x)<2.5;
        shell.box(p.semanticRole==='roof_slab'?timber:wall,x,y-h/2,z,w,h,d);
        if(p.semanticRole==='room_wall'&&h>2&&w*d<7){
          const long=w>d, span=long?w:d;
          const sides=Math.max(1,Math.ceil(span/2.45));
          for(let j=0;j<sides;j++){
            const a=(j-(sides-1)/2)*span/sides;
            shell.box(timber,x+(long?a:0),y-h/2,z+(long?0:a),long?.112:w+.055,h,long?d+.055:.112);
          }
          shell.box(nearDoor?timber:'stone',x,y-h/2,z,w+.05,.19,d+.05);
          shell.box(timber,x,y+h/2-.15,z,w+.025,.15,d+.025);
        }
      }
    }
    const excludedRoof=id==='repair-home'&&p.semanticRole==='roof_slab';
    if(p.colliderRequested&&!excludedRoof){
      assert(['support','obstacle'].includes(support));
      const [a, ,b]=rotation;assert(Math.abs(a)+Math.abs(b)<.00001,p.partId);
      hulls.push({id:id+'-'+p.partId,role:support==='support'?'Ground':'Wall',worldCenter:toWorld(c,p.position),sizeMeters:p.size,yawRadians:yaw});
    }
  }
  const r=c.roof.map(v=>v.slice());if(id==='repair-home')r[0][4]=house.eaves;
  for(const a of r)shell.gable(a,roof,wall,{open:id==='repair-home'});
  shell.box(timber,...(doorAxis===2?[0,doorHeight+.015,0,.26,.20,doorWidth+.44]:[0,doorHeight+.015,0,doorWidth+.44,.20,.26]));
  for(const side of [-1,1])shell.box(timber,...(doorAxis===2?[0,0,side*(doorWidth*.5+.075),.245,doorHeight,.15]:[side*(doorWidth*.5+.075),0,0,.15,doorHeight,.245]));
  addAsset('shell',shell.glb());
  // Author work surfaces as real project art, each with its own collision
  // break-out, separate from the original published structural result.
  const props=new CraftMesh();
  for(const p of c.fixtures){
    const model=new CraftMesh();artForFixture(model,p);artForFixture(props,p);
    const {min,max}=model.glb(),size=max.map((v,i)=>v-min[i]);
    hulls.push({id:id+'-work-'+p.id,role:'Wall',worldCenter:toWorld(c,max.map((v,i)=>(v+min[i])*.5)),sizeMeters:size,yawRadians:0});
  }
  addAsset('equipment',props.glb());
  const variants=[];
  if(id==='repair-home'){
    const roofMesh=new CraftMesh(),hearthMesh=new CraftMesh(),lockMesh=new CraftMesh();
    const [x0,z0,x1,z1,ye,yr]=r[0],mid=(x0+x1)/2,start=z0+(z1-z0)*.47;
    roofMesh.quad('herb',[x0-.2,ye,start],[mid,yr,start],[mid,yr,z1+.19],[x0-.2,ye,z1+.19]);
    roofMesh.quad('herb',[mid,yr,start],[x1+.2,ye,start],[x1+.2,ye,z1+.19],[mid,yr,z1+.19]);
    hearthMesh.lathe('fire',5.2,.25,-3.04,[[.30,0],[.25,.18],[.085,.52],[.014,.61]],10);
    hearthMesh.box('darkWood',5.15,.215,-3.05,.68,.12,.31);
    lockMesh.box('metal',.15,.82,-doorWidth/2-.075,.15,.21,.16);
    lockMesh.box('darkIron',.15,.91,-doorWidth/2-.235,.11,.07,.26);
    for(const [bit,k,asset] of [[1,'roof-repair',roofMesh],[2,'hearth-repair',hearthMesh],[4,'latch-repair',lockMesh]]){
      const a=asset.glb(),path=out+k+'.glb';write(path,a.bytes);
      variants.push({repairBit:bit,asset:{id:id+'-'+k,path,sha256:sha(a.bytes),localBounds:{min:a.min,max:a.max},worldPosition:c.door,yawRadians:0}});
    }
    // Do not mount the old prefab. This overlay is the same state mutation as before,
    // observed with the existing repairMask; none of the variants adds a door blocker.
    unresolved.push('The host must project original repairMask on the three variant assets and must not spawn the old-position prefab.');
  }
  const services=c.services.map(({xz,yaw,...s})=>({...s,at:toWorld(c,[xz[0],0,xz[1]]),yaw}));
  const authoredPrompts=services.filter(s=>['staticProp','newStaticProp','voxelActor'].includes(s.kind));
  const inflated=.34+.035;
  // This is a conservative preflight against the actual source shapes at each
  // annotated foot position. It is not a substitute for a native player sweep.
  const anchorChecks=authoredPrompts.map(s=>{
    let min=Infinity,blocker=null;
    for(const h of hulls){
      const p=h.worldCenter,d=h.sizeMeters;
      if(h.role!=='Wall'||p[1]+d[1]/2<s.at[1]+.10||p[1]-d[1]/2>s.at[1]+1.75)continue;
      const local=yawVector(s.at.map((v,i)=>v-p[i]),-h.yawRadians);
      const dist=Math.hypot(Math.max(0,Math.abs(local[0])-d[0]/2),Math.max(0,Math.abs(local[2])-d[2]/2));
      if(dist<min){min=dist;blocker=h.id;}
    }
    return {id:s.id,minimumObstacleClearanceMeters:min,closest:blocker,aboveStandingRadius:min>=inflated};
  });
  const blocked=anchorChecks.filter(a=>!a.aboveStandingRadius);
  if(blocked.length)unresolved.push(...blocked.map(a=>`Standing foot of ${a.id} intersects ${a.closest}`));
  const variantFloor=c.foundation?pin(prefix+'../'+c.foundation):null;
  if(variantFloor)variantFloor.path=variantFloor.path.replace('Interiors/../','');
  const result={schema:'isekai.greenfall.service_interior.binding.v1',status:'offline_candidate_not_runtime_verified',buildingId:id,
    authoredVisuals:pin(config),town:pin(designPath),source:pin(source),geometry:pin(geometry),
    ...(smithSalvage?{serviceAuthoring:pin(smithSalvagePath)}:{}),
    runtimeVerified:false,actorPlaytestAuthorized:false,door:{at:c.door,outward:c.outward,width:doorWidth,height:doorHeight},
    floorFoundation:variantFloor,assets:meshes,colliders:hulls,services,variantAssets:variants,
    retirePrefixes:c.retirePrefixes,retireStaticVisualIds:c.retireStaticVisualIds,staticAuthorSanity:{anchorChecks},unresolved};
  asJson(out+'binding.json',result);
  console.log(JSON.stringify({buildingId:id,geometrySha256:result.geometry.sha256,bindingSha256:sha(bytes(out+'binding.json')),
    assets:meshes.length,colliders:hulls.length,promptAnchorCount:authoredPrompts.length,variants:variants.length,unresolved}));
}
