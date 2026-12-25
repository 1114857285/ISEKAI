// Isekai-specific geometry only: writes new GLBs beside the source, never a live binding.
import {createHash} from 'node:crypto';
import assert from 'node:assert/strict';
import {readFileSync,writeFileSync} from 'node:fs';
const at=(p)=>new URL(p,import.meta.url);
const p=(p)=>new URL(`../../../../../../${p}`,import.meta.url);
const read=(path)=>readFileSync(p(path));
const root='Res/IsekaiSandbox/GreenfallDoubleBridge/';
const output=root+'Interiors/inn/WestApronR1/';
const local=(name)=>readFileSync(at(name));
const sha=(b)=>createHash('sha256').update(b).digest('hex');
const author=JSON.parse(local('west-apron.authoring.v1.json'));
const ter=root+'TownGround/NorthValleyR1/';
const terrain=read(ter+'greenfall-double-bridge-town.dxterrain');
const ground=JSON.parse(read(ter+'ground-authoring.json'));
const bindingPath=root+'whole-town-north-valley-r2.binding.json',binding=JSON.parse(read(bindingPath));
const northValleyHash=sha(terrain);
assert.equal(northValleyHash,author.terrainSha256);
assert.equal(northValleyHash,ground.sha256);
assert.equal(northValleyHash,binding.wholeGroundSha256);
const door=binding.interiorReplacements.find(r=>r.buildingId==='inn').door;
assert.deepEqual(door.at,author.westDoor.at);
assert.deepEqual(door.outward,[-1,0,0]);
assert(Math.abs(door.width-author.westDoor.width)<1e-6);
assert(Math.abs(door.height-author.westDoor.height)<1e-6);
const floor=binding.hulls.find(r=>r.id===author.westDoor.supportOwner);
assert(floor.ground&&floor.at[0]-floor.size[0]/2===door.at[0]);
assert(Math.abs(floor.at[1]+floor.size[1]/2-door.at[1])<1e-7);

const xs=ground.origin[0],zs=ground.origin[1],step=ground.spacing;
const grid=terrain.toString('utf8').split(/\r?\n/u).filter(line=>line.startsWith('heightRow')).map(line=>line.split('=')[1].split(',').map(Number));
assert(grid.length===ground.n&&grid.every(row=>row.length===ground.n));
function h(x,z){
  const u=(x-xs)/step,v=(z-zs)/step,i=Math.floor(u),j=Math.floor(v),a=u-i,b=v-j;
  const [bl,br,tl,tr]=[grid[j][i],grid[j][i+1],grid[j+1][i],grid[j+1][i+1]];
  return b>=a?bl+(tr-tl)*a+(tl-bl)*b:bl+(br-bl)*a+(tr-br)*b;
}
function clip(poly,evalFn){
  const out=[];
  for(let i=0;i<poly.length;i++){
    const a=poly[i],b=poly[(i+1)%poly.length],u=evalFn(a),v=evalFn(b);
    if(u>=0)out.push(a);
    if((u<0)!==(v<0))out.push(a.map((p,k)=>p+(b[k]-p)*u/(u-v)));
  }
  return out;
}
function bounds2(poly){
  return [0,1].map(k=>[Math.min(...poly.map(p=>p[k])),Math.max(...poly.map(p=>p[k]))]);
}
function byActualTriangles(poly,fn){
  const [[a,b],[c,d]]=bounds2(poly);
  for(let i=Math.floor((a-xs)/step);i<=Math.floor((b-xs)/step);i++)for(let j=Math.floor((c-zs)/step);j<=Math.floor((d-zs)/step);j++){
    const x=xs+i*step,z=zs+j*step;
    const cell=clip(clip(clip(clip(poly,p=>p[0]-x),p=>x+step-p[0]),p=>p[1]-z),p=>z+step-p[1]);
    if(cell.length<3)continue;
    for(const sign of [-1,1]){
      const triangle=clip(cell,p=>sign*((p[0]-x)-(p[1]-z)));
      if(triangle.length>=3)fn(triangle);
    }
  }
}

const pigments={
  shale:[.37,.337,.270],paleShale:[.425,.384,.302],brownShale:[.366,.310,.253],grayShale:[.317,.305,.257],
  bevel:[.271,.248,.211],earthFacing:[.239,.214,.180], stainedOak:[.245,.147,.079],oakEnd:[.108,.064,.035],
  signField:[.104,.190,.156],signCut:[.711,.468,.201],signShade:[.454,.261,.091],iron:[.105,.092,.071]
};
class Mesh {
  constructor(){this.parts=new Map();this.count=0;}
  tri(k,a,b,c,uv){
    const u=b.map((v,i)=>v-a[i]),w=c.map((v,i)=>v-a[i]),
      n=[u[1]*w[2]-u[2]*w[1],u[2]*w[0]-u[0]*w[2],u[0]*w[1]-u[1]*w[0]], l=Math.hypot(...n);
    if(l<1e-11)return;
    if(!this.parts.has(k))this.parts.set(k,{p:[],n:[],uv:[]});
    const part=this.parts.get(k),normal=n.map(d=>d/l),major=n.map(Math.abs).indexOf(Math.max(...n.map(Math.abs))),
      axes=[[2,1],[0,2],[0,1]][major];
    for(const p of [a,b,c]){part.p.push(...p);part.n.push(...normal);part.uv.push(...(uv?uv(p):[p[axes[0]],p[axes[1]]]));}
    this.count++;
  }
  quad(k,a,b,c,d){this.tri(k,a,b,c);this.tri(k,a,c,d);}
  prism(k,poly,z0,z1){
    for(let i=1;i+1<poly.length;i++){
      this.tri(k,[...poly[0],z1],[...poly[i],z1],[...poly[i+1],z1]);
      this.tri(k,[...poly[0],z0],[...poly[i+1],z0],[...poly[i],z0]);
    }
    for(let i=0;i<poly.length;i++){
      const a=poly[i],b=poly[(i+1)%poly.length];this.quad(k,[...a,z0],[...b,z0],[...b,z1],[...a,z1]);
    }
  }
  box(k,x0,y0,z0,x1,y1,z1){this.prism(k,[[x0,y0],[x1,y0],[x1,y1],[x0,y1]],z0,z1);}
  export(){
    const min=[Infinity,Infinity,Infinity],max=[-Infinity,-Infinity,-Infinity],files=[];
    let size=0;
    const G={asset:{version:'2.0',generator:'Isekai – west inn entrance'},scenes:[{nodes:[0]}],scene:0,
      nodes:[{mesh:0}],meshes:[{primitives:[]}],materials:[],accessors:[],bufferViews:[],buffers:[{byteLength:0}]};
    const buffer=(values,type,position)=>{
      const view=G.bufferViews.length,id=G.accessors.length,width=type==='VEC3'?3:2,x=Buffer.alloc(values.length*4),
        localMin=[Infinity,Infinity,Infinity],localMax=[-Infinity,-Infinity,-Infinity];
      assert(values.length%width===0);
      values.forEach((v,k)=>{
        const f=Math.fround(v),axis=k%width;assert(Number.isFinite(f));x.writeFloatLE(f,k*4);
        if(position){localMin[axis]=Math.min(localMin[axis],f);localMax[axis]=Math.max(localMax[axis],f);}
      });
      if(position)localMin.forEach((v,k)=>{min[k]=Math.min(min[k],v);max[k]=Math.max(max[k],localMax[k]);});
      G.bufferViews.push({buffer:0,byteOffset:size,byteLength:x.length,target:34962});
      G.accessors.push({bufferView:view,componentType:5126,count:values.length/width,type,...(position?{min:localMin,max:localMax}:{})});
      size+=x.length;files.push(x);return id;
    };
    for(const [name,part] of this.parts){
      const mat=G.materials.length;
      G.materials.push({name,pbrMetallicRoughness:{baseColorFactor:[...pigments[name],1],roughnessFactor:.86,metallicFactor:name==='iron'?.24:0}});
      G.meshes[0].primitives.push({material:mat,attributes:{POSITION:buffer(part.p,'VEC3',true),NORMAL:buffer(part.n,'VEC3',false),TEXCOORD_0:buffer(part.uv,'VEC2',false)}});
    }
    const bin=Buffer.concat(files);G.buffers[0].byteLength=bin.length;
    const text=Buffer.from(JSON.stringify(G),'utf8'),body=Buffer.concat([text,Buffer.alloc((4-text.length%4)%4,32)]),
      head=Buffer.alloc(20),binHead=Buffer.alloc(8);
    assert(bin.length%4===0&&body.length%4===0);
    head.writeUInt32LE(0x46546c67);head.writeUInt32LE(2,4);head.writeUInt32LE(28+body.length+bin.length,8);
    head.writeUInt32LE(body.length,12);head.writeUInt32LE(0x4e4f534a,16);
    binHead.writeUInt32LE(bin.length);binHead.writeUInt32LE(0x004e4942,4);
    return {data:Buffer.concat([head,body,binHead,bin]),min,max,materialSlots:G.materials.length};
  }
}

const A=author.apron,[start,knee,end]=A.centerline;
const len1=Math.hypot(knee[0]-start[0],knee[1]-start[1]),len2=end[0]-knee[0],length=len1+len2,stop=length-(end[0]-A.stopX);
const cosine=(knee[0]-start[0])/len1,sine=(knee[1]-start[1])/len1;
const startNormal=[-sine,cosine],endNormal=[0,1],miter=[-sine/(1+cosine),1];
function station(s,l){
  if(s<=len1){
    const k=s/len1,n=startNormal.map((v,i)=>v+(miter[i]-v)*k);
    return start.map((v,i)=>v+(knee[i]-v)*k+n[i]*l*A.width*.5);
  }
  const x=knee[0]+s-len1,k=Math.min(1,(s-len1)/1.25),n=miter.map((v,i)=>v+(endNormal[i]-v)*k);
  const taper=Math.min(1,Math.max(0,(x-A.taperFromX)/(A.taperToX-A.taperFromX)));
  const hw=(A.width+(A.taperWidth-A.width)*taper)*.5;
  return [x+n[0]*l*hw,knee[1]+n[1]*l*hw];
}
const apronOrigin=[start[0],h(...start),start[1]],cueOrigin=[author.cue.xz[0],h(...author.cue.xz),author.cue.xz[1]];
const apron=new Mesh();
let stones=0,surfaceTri=0,lowestCap=Infinity,highestCap=-Infinity,highestAtSill=-Infinity;
const withDepth=([x,z,depth])=>[x-apronOrigin[0],h(x,z)-apronOrigin[1]+depth,z-apronOrigin[2]];
function cap(mat,pieces){
  const p=clip(pieces,v=>A.stopX-v[0]);
  if(p.length<3)return;
  // Keep original deck seam and keep all new cap surfaces above terrain; all
  // interpolation is within its real support triangle, never across a diagonal.
  for(const east of [false,true]){
    const shape=clip(p,v=>east?v[0]-A.settleFromX:A.settleFromX-v[0]);
    if(shape.length<3)continue;
    byActualTriangles(shape,poly=>{
      const resolved=poly.map(([x,z,d])=>{
        if(east)d=sillLift(x,d);
        lowestCap=Math.min(lowestCap,d);highestCap=Math.max(highestCap,d);
        if(x>=A.stopX-.04)highestAtSill=Math.max(highestAtSill,h(x,z)+d);
        return withDepth([x,z,d]);
      });
      for(let i=1;i+1<resolved.length;i++){
        const [a,b,c]=[resolved[0],resolved[i],resolved[i+1]],
          windingY=(b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]);
        if(windingY>0)apron.tri(mat,a,b,c,p=>[p[0],p[2]]);else apron.tri(mat,a,c,b,p=>[p[0],p[2]]);
        if(Math.abs(windingY)>1e-11)surfaceTri++;
      }
    });
  }
}
function sillLift(x,d){
  const t=Math.min(1,Math.max(0,(x-A.settleFromX)/(A.stopX-A.settleFromX)));
  return d+(Math.min(d,.006)-d)*t;
}
function edge(mat,a,b){
  const breakpoints=[0,1];
  for(const [i,origin] of [[0,xs],[1,zs]]){
    if(Math.abs(b[i]-a[i])<1e-12)continue;
    const first=Math.ceil((Math.min(a[i],b[i])-origin)/step),last=Math.floor((Math.max(a[i],b[i])-origin)/step);
    for(let j=first;j<=last;j++){
      const t=(origin+j*step-a[i])/(b[i]-a[i]);if(t>0&&t<1)breakpoints.push(t);
    }
  }
  if(Math.abs(b[0]-a[0])>1e-12){
    for(const x of [A.settleFromX,A.stopX]){const t=(x-a[0])/(b[0]-a[0]);if(t>0&&t<1)breakpoints.push(t);}
  }
  const diff=(p)=>p[0]-xs-(p[1]-zs),r=diff(a),s=diff(b);
  if(Math.abs(s-r)>1e-12){
    for(let j=Math.ceil(Math.min(r,s)/step);j<=Math.floor(Math.max(r,s)/step);j++){
      const t=(j*step-r)/(s-r);if(t>0&&t<1)breakpoints.push(t);
    }
  }
  breakpoints.sort((x,y)=>x-y);
  const lerp=t=>a.map((v,k)=>v+(b[k]-v)*t);
  for(let i=1;i<breakpoints.length;i++){
    const p=lerp(breakpoints[i-1]),q=lerp(breakpoints[i]);
    if(p[0]>A.stopX+1e-8||q[0]>A.stopX+1e-8)continue;
    const d=(v)=>[v[0],v[1],v[0]>=A.settleFromX?sillLift(v[0],v[2]):v[2]];
    const s=withDepth(d(p)),t=withDepth(d(q)),u=withDepth([p[0],p[1],-.040]),v=withDepth([q[0],q[1],-.040]);
    apron.quad(mat,s,t,v,u);
  }
}
const srand=(x)=>Math.abs(Math.sin(x*36.417+1.137)*47683.231)%1;
const materials=['shale','paleShale','brownShale','grayShale'];
function stone(s0,s1,t0,t1,r,c){
  const w=(s1-s0),d=(t1-t0),k1=Math.min(.074,w*.16),k2=Math.min(.045,d*.14),
    lift=.010+.005*srand(r*11+c),low=.0045+.0015*srand(r*17+c);
  const p=[
    [s0,t0+k2],[s0+k1,t0],[s1-k1*.84,t0],[s1,t0+k2*.78],[s1,t1-k2],[s1-k1,t1],[s0+k1*.98,t1],[s0,t1-k2*.78]
  ];
  const x=(s0+s1)/2,z=(t0+t1)/2;
  const outer=p.map(([a,b])=>[...station(a,b),low]),inner=p.map(([a,b])=>[...station(x+(a-x)*.91,z+(b-z)*.92),lift]);
  const mat=materials[Math.floor(srand(r*7+c*19)*4)];
  if(Math.min(...inner.map(p=>p[0]))>A.stopX)return;
  stones++;
  cap(mat,inner);
  for(let i=0;i<p.length;i++){
    const j=(i+1)%p.length;
    cap(i===0||i===1||i>=6?'bevel':mat,[outer[i],outer[j],inner[j],inner[i]]);
    edge('earthFacing',outer[i],outer[j]);
  }
}
// Never let a stone span the centreline's change of direction. Each bank of
// the shared miter uses one metre-space frame at the joint.
let r=0;
for(const [a,b] of [[0,len1],[len1,stop]]){
  let x=a;
  while(x<b-.08){
    const target=.40+.15*srand(7*r),y=b-x-target<.28?b:x+target;
    const rails=[-.98,-.70,-.325,.02,.37,.71,.98];
    for(let c=0;c+1<rails.length;c++){
      const irregular=(i)=>i===0||i===rails.length-1?0:.043*(srand(r*5+i*17)-.5);
      const island=Math.min(1,x/.95);
      const min=rails[c]+irregular(c)+.008,max=rails[c+1]+irregular(c+1)-.008;
      if(x<.12&&(c===0||c===rails.length-2))continue;
      stone(x+.010,y-.010,min*(.84+.16*island),max*(.84+.16*island),r,c);
    }
    x=y;r++;
  }
}
assert(lowestCap>=.0035 && highestCap<=.01500001 && highestAtSill<author.westDoor.at[1],JSON.stringify({lowestCap,highestCap,highestAtSill}));

const C=author.cue,cue=new Mesh(),a=C.panelOffsetX-C.panelWidth*.5,b=C.panelOffsetX+C.panelWidth*.5,y0=C.centerYAboveGrade-C.panelHeight*.5,y1=C.centerYAboveGrade+C.panelHeight*.5;
cubeFoot('grayShale',C.baseWidth*.5,C.baseDepth*.5,-.032,.137);
function cubeFoot(m,x,z,y0,y1){cue.box(m,-x,y0,-z,x,y1,z);}
cue.box('stainedOak',-.07,.10,-.07,.069,2.56,.068);
cue.box('oakEnd',-.081,2.58,-.074,.081,2.637,.074);
cue.box('oakEnd',-.078,2.50,-.077,.758,2.571,.077);
cue.prism('stainedOak',[[.04,2.141],[.075,2.112],[.365,2.493],[.324,2.527]],-.039,.038);
for(const x of [a+.11,b-.10]){
  cue.box('iron',x-.014,y1-.005,-.017,x+.014,2.512,.018);
  cue.box('iron',x-.033,2.479,-.022,x+.033,2.520,.022);
}
const plate=(x0,x1,h0,h1,bevel)=>[[x0,h0+bevel],[x0+bevel,h0],[x1-bevel,h0],[x1,h0+bevel],[x1,h1-bevel],[x1-bevel,h1],[x0+bevel,h1],[x0,h1-bevel]];
cue.prism('stainedOak',plate(a,b,y0,y1,.047),-C.panelHalfDepth,C.panelHalfDepth);
const frame=plate(a+.028,b-.028,y0+.028,y1-.028,.031);
cue.prism('signField',frame,C.panelHalfDepth,C.panelHalfDepth+.009);
cue.prism('signField',frame,-C.panelHalfDepth-.009,-C.panelHalfDepth);
const iconX=C.panelOffsetX-.035,iconY=C.centerYAboveGrade;
const motif=points=>points.map(([x,y])=>[x+iconX,y+iconY]);
for(const side of [-1,1]){
  const carve=(m,points,d,e)=>cue.prism(m,motif(points),Math.min(d*side,e*side),Math.max(d*side,e*side));
  // Solid staves plus an open geometric handle, not a painted decal.
  carve('signCut',[[-.116,-.122],[.093,-.122],[.108,.112],[-.120,.112]],.051,.071);
  carve('signShade',[[-.124,-.111],[.099,-.111],[.099,-.088],[-.124,-.088]],.071,.078);
  carve('signShade',[[-.128,.075],[.116,.075],[.116,.100],[-.128,.100]],.071,.078);
  carve('signCut',[[.100,.032],[.163,.025],[.185,.063],[.124,.081],[.101,.071]],.050,.070);
  carve('signCut',[[.158,-.055],[.188,-.050],[.185,.063],[.156,.029]],.050,.070);
  carve('signCut',[[.093,-.100],[.158,-.082],[.188,-.050],[.158,-.045],[.104,-.070]],.050,.070);
  for(const x of [-.065,-.005,.055])carve('signShade',[[x,-.086],[x+.007,-.086],[x+.006,.071],[x-.001,.071]],.069,.074);
}

function packageAsset(mesh,id,filename,origin){
  const f=mesh.export(),name=output+filename;
  writeFileSync(at(filename),f.data);
  return {id,path:name,sha256:sha(f.data),localBounds:{min:f.min,max:f.max},worldPosition:origin,yawRadians:0,
    boundsWorld:{min:f.min.map((v,i)=>v+origin[i]),max:f.max.map((v,i)=>v+origin[i])},fileBytes:f.data.length,triangles:mesh.count,materials:f.materialSlots,
    isNonIndexed:true,textureCount:0,changesPhysicalSupport:false};
}
const assets=[packageAsset(apron,'inn-west-apron-r1','inn-west-apron-r1.glb',apronOrigin),
  packageAsset(cue,'inn-west-tankard-r1','inn-west-tankard-r1.glb',cueOrigin)];
assert(assets[0].boundsWorld.max[0]<door.at[0]-.055);
assert(assets[1].boundsWorld.min[2]>door.at[2]+door.width*.5);
assert(assets.every(a=>a.triangles<8500));
const report={schema:'isekai.greenfall.inn_west_approach.assets.v1',status:'candidate_only_not_mounted_or_runtime_verified',
  authoredSourceSha256:sha(local('west-apron.authoring.v1.json')),bindReferenceSha256:sha(read(bindingPath)),
  terrainSha256:northValleyHash,angle:0,door,supportOwner:floor.id,assets,originalR2AndGameplayBindingsUnchanged:true,
  measurements:{stones,surfaceTri,lowestCap,highestCap,highestAtSill,apronClearOfDoorPlaneMeters:door.at[0]-assets[0].boundsWorld.max[0],
    signPanelWorldPosition:[cueOrigin[0]+C.panelOffsetX,cueOrigin[1]+C.centerYAboveGrade,cueOrigin[2]],
    signPanelBottomWorldY:cueOrigin[1]+y0,signBaseFootprint:[C.baseWidth,C.baseDepth]}};
writeFileSync(at('assets.candidate.v1.json'),JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify(report));
