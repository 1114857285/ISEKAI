// Isekai authoring measure only. Native Runtime/physics/SDK topology and Actor
// acceptance are intentionally not issued by this projected-box check.
import {readFileSync,writeFileSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
const dir=fileURLToPath(new URL('./',import.meta.url));
const read=p=>JSON.parse(readFileSync(dir+p,'utf8'));
const source=read('service-authoring.v1.json');
const margin=.375,pitch=.12,limit=32;
const centreStep=.72;
const hyp=Math.hypot;
const round=v=>Number(v.toFixed(4));
for(const id of Object.keys(source.buildings)){
  const b=read(id+'/binding.json'),p=b.door.at;
  const local=(x,z)=>[p[0]+x,p[2]+z];
  const ground=b.colliders.filter(h=>h.role==='Ground'&&Math.abs(h.worldCenter[1]+h.sizeMeters[1]/2-p[1])<.01);
  const walls=b.colliders.filter(h=>h.role==='Wall'&&h.worldCenter[1]+h.sizeMeters[1]/2>p[1]+.12&&h.worldCenter[1]-h.sizeMeters[1]/2<p[1]+1.76);
  const stood=(x,z)=>ground.some(h=>Math.abs(x-h.worldCenter[0])<=h.sizeMeters[0]/2+.001&&Math.abs(z-h.worldCenter[2])<=h.sizeMeters[2]/2+.001);
  const hits=(x,z,h)=>{
    const [hx, ,hz]=h.worldCenter,[wx, ,wz]=h.sizeMeters;
    const a=x-hx,d=z-hz,c=Math.cos(h.yawRadians),s=Math.sin(h.yawRadians);
    return hyp(Math.max(0,Math.abs(c*a-s*d)-wx/2),Math.max(0,Math.abs(s*a+c*d)-wz/2))<margin;
  };
  const allowed=(x,z)=>stood(x,z)&&!walls.some(h=>hits(x,z,h));
  const door=[-b.door.outward[0]*centreStep,-b.door.outward[2]*centreStep];
  const index=v=>Math.round(v/pitch);
  const key=(i,j)=>i+'_'+j;
  const q=[[index(door[0]),index(door[1])]], costs=new Map([[key(...q[0]),0]]);
  if(!allowed(...local(q[0][0]*pitch,q[0][1]*pitch)))costs.clear();
  for(let k=0;k<q.length&&costs.size;k++){
    const [i,j]=q[k],cost=costs.get(key(i,j));
    for(const [a,d] of [[1,0],[0,1],[-1,0],[0,-1]]){
      const u=i+a,v=j+d,id=key(u,v);
      if(Math.abs(u*pitch)>limit||Math.abs(v*pitch)>limit||costs.has(id))continue;
      if(!allowed(...local((i+u)*.5*pitch,(j+v)*.5*pitch))||!allowed(...local(u*pitch,v*pitch)))continue;
      costs.set(id,cost+1);q.push([u,v]);
    }
  }
  const interiorOnly=b.services.filter(s=>s.kind!=='unboundNewStaticProp');
  const results=interiorOnly.map(s=>{
    const x=s.at[0]-p[0],z=s.at[2]-p[2],facing=x*b.door.outward[0]+z*b.door.outward[2];
    if(facing>0)return {id:s.id,status:'exterior_use_not_covered'};
    const i0=index(x),j0=index(z);
    let best=Infinity;
    for(let i=i0-3;i<=i0+3;i++)for(let j=j0-3;j<=j0+3;j++){
      if(hyp(i*pitch-x,j*pitch-z)>.30)continue;
      const step=costs.get(key(i,j));if(step!==undefined)best=Math.min(best,step*pitch);
    }
    return {id:s.id,nearestSupportedWalkCostMeters:Number.isFinite(best)?round(best):null,status:Number.isFinite(best)?'candidate_reachable':'unverified_or_blocked'};
  });
  writeFileSync(dir+id+'/footprint.authoring-check.json',JSON.stringify({buildingId:id,
    status:'static_interior_projection_only',gridMeters:pitch,clearanceRadius:margin,notes:'Orthogonal box projection and 0.12m sample grid. Door approach origin already inside. No native contacts, real door motion, terrain, Controller, scene, graphics or gameplay asserted.',
    interiorDoorSeedWorldXZ:local(...door),samples:costs.size,results},null,2)+'\n');
  console.log(id,JSON.stringify(results));
}
