// Shared deterministic design solver. Runtime geometry/physics remain authoritative.
const EPS=1e-7;
import {validatePartitionDesign,effectivePartition} from './partition-design.mjs';
// Authored endpoints are room-local canvas coordinates, never world transforms.
export function validateDrawnWall(w){
 if(!w||Object.keys(w).some(k=>!['id','mechanism','start','end','thickness','height','description','representation'].includes(k))||
 !/^[a-z][a-z0-9_-]{0,55}$/.test(w.id)||w.mechanism!=='drawn_wall'||
 ![w.start,w.end].every(p=>Array.isArray(p)&&p.length===2&&p.every(v=>Number.isFinite(v)&&Math.abs(v)<=500))||
 ![w.height,w.thickness].every(Number.isFinite)||w.height<.7||w.height>2.6||w.thickness<.2||w.thickness>.8||
 Math.hypot(w.end[0]-w.start[0],w.end[1]-w.start[1])<.1)throw Error('画线墙数据无效：线长至少 0.1m，厚 0.2–0.8m、高 0.7–2.6m。');
 validatePartitionDesign(w);
}
export function drawnWallGeometry(room,w){
 validateDrawnWall(w);
 w=effectivePartition(room,w);
 const start=[room.x+w.start[0],room.y+w.start[1]],end=[room.x+w.end[0],room.y+w.end[1]],dx=end[0]-start[0],dy=end[1]-start[1],length=Math.hypot(dx,dy);
 const nx=-dy/length*w.thickness/2,ny=dx/length*w.thickness/2;
 return {start,end,length,center:[(start[0]+end[0])/2,(start[1]+end[1])/2],yaw:Math.atan2(dy,dx),
  polygon:[[start[0]+nx,start[1]+ny],[end[0]+nx,end[1]+ny],[end[0]-nx,end[1]-ny],[start[0]-nx,start[1]-ny]]};
}
// Exact convex wall-footprint clipping against disjoint floor rectangles.
// AABB containment alone would miss a concave-room notch beneath the wall.
export function clippedWallArea(poly,r){
 let out=poly;
 for(const [axis,limit,sign]of [[0,r.x,1],[0,r.x+r.w,-1],[1,r.y,1],[1,r.y+r.h,-1]]){
  const input=out;out=[];
  for(let i=0;i<input.length;i++){
   const a=input[i],b=input[(i+1)%input.length],ai=sign*(a[axis]-limit)>=-EPS,bi=sign*(b[axis]-limit)>=-EPS;
   if(ai)out.push(a);
   if(ai!==bi){const t=(limit-a[axis])/(b[axis]-a[axis]);out.push(a.map((v,k)=>v+t*(b[k]-v)));}
  }
 }
 return Math.abs(out.reduce((sum,a,i)=>{const b=out[(i+1)%out.length];return sum+a[0]*b[1]-b[0]*a[1];},0))/2;
}
export function validatePartition(s){
 if(!s||Object.keys(s).some(k=>!['id','mechanism','axis','lengthRatio','thickness','height'].includes(k))||
   !/^[a-z][a-z0-9_-]{0,35}$/.test(s.id)||s.mechanism!=='two_sided_bypass'||!['x','y'].includes(s.axis)||
   ![s.lengthRatio,s.thickness,s.height].every(Number.isFinite)||s.lengthRatio<=0||s.lengthRatio>=1||
   s.thickness<.2||s.thickness>.8||s.height<.7||s.height>2.6)throw Error('隔墙参数无效：支持两端绕行，厚 0.2–0.8m、高 0.7–2.6m。');
}
export function circulationWidth(calibration){
 if(!calibration)return {required:1.25,physical:null,source:'authoring_preview_not_project_calibration'};
 const p=calibration.player,c=calibration.camera;
 if(!p||!c||![p.capsuleRadiusMeters,p.capsuleHeightMeters,p.skinWidthMeters,c.collisionRadiusMeters].every(Number.isFinite)||
 p.capsuleRadiusMeters<=0||p.skinWidthMeters<=0||p.capsuleHeightMeters<2*p.capsuleRadiusMeters||c.collisionRadiusMeters<0||calibration.coordinateSystem?.worldUnitsPerMeter!==1)throw Error('project_calibration_required');
 const physical=2*(p.capsuleRadiusMeters+p.skinWidthMeters);
 return {required:Math.max(1.25,physical+2*c.collisionRadiusMeters),physical,source:'project_calibration_with_authoring_design_margin'};
}
const overlaps=(a,b)=>Math.min(a.x+a.w,b.x+b.w)>Math.max(a.x,b.x)+EPS&&Math.min(a.y+a.h,b.y+b.h)>Math.max(a.y,b.y)+EPS;
export function solvePartition(rects,s,requiredWidth,{margin=0,protectedAreas=[]}={}){
 validatePartition(s);
 const candidates=rects.map(r=>{
  const long=(s.axis==='x'?r.w:r.h)-2*margin,wide=(s.axis==='x'?r.h:r.w)-2*margin;
  const length=long*s.lengthRatio,endClearance=(long-length)/2,sideClearance=(wide-s.thickness)/2;
  const w=s.axis==='x'?length:s.thickness,h=s.axis==='x'?s.thickness:length;
  return {r,long,wide,length,endClearance,sideClearance,rect:{x:r.x+(r.w-w)/2,y:r.y+(r.h-h)/2,w,h}};
 }).filter(v=>Math.min(v.endClearance,v.sideClearance)+EPS>=requiredWidth&&!protectedAreas.some(a=>overlaps(v.rect,a)))
 .sort((a,b)=>(b.r.w*b.r.h-a.r.w*a.r.h)||a.r.id.localeCompare(b.r.id));
 if(!candidates.length)throw Error('隔墙放不下：需保留两端、两侧通道和原门口。请缩短隔墙、换方向或扩大房间；未缩小角色或移动房门。');
 const v=candidates[0],end=v.length/2+v.endClearance/2,side=s.thickness/2+v.sideClearance/2;
 const local=(a,b)=>s.axis==='x'?[a,-b]:[b,-a],source=local(0,-side),target=local(0,side);
 return {...v,routes:[-1,1].map(sign=>({id:sign<0?'negative-end':'positive-end',points:[source,local(sign*end,-side),local(sign*end,side),target]})),directProbe:{from:source,to:target}};
}
