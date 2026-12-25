// Shared by the offline editor and CLI. This is authoring, never Runtime proof.
import {validateInteriorSelection} from './interior-recipes.mjs';
import {effectivePartition,requirePartitionDesign,partitionAssembly} from './partition-design.mjs';
import {validatePartition,circulationWidth,solvePartition,validateDrawnWall,drawnWallGeometry,clippedWallArea} from './secondary-space.mjs';
import {VERTICAL_SCHEMA,isVertical,parseVertical,interpretVertical,inspectVertical,assessVertical,verticalFloorPatches} from './vertical-model.mjs';
export {drawnWallGeometry} from './secondary-space.mjs';
// Deterministic authoring geometry. Not a collision engine or Runtime verdict.
const GEO_EPS=1e-7;
const geoNear=(a,b)=>Math.abs(a-b)<GEO_EPS;
const geoFail=(ok,message)=>{if(!ok)throw Error(message);};
export const roomOutline=r=>r.outline||[[r.x,r.y],[r.x+r.w,r.y],[r.x+r.w,r.y+r.h],[r.x,r.y+r.h]];
const signedArea=p=>p.reduce((s,a,i)=>{const b=p[(i+1)%p.length];return s+a[0]*b[1]-b[0]*a[1];},0)/2;
export const area=p=>Math.abs(signedArea(p));
export function bounds(p){const xs=p.map(v=>v[0]),ys=p.map(v=>v[1]);return{x:Math.min(...xs),y:Math.min(...ys),w:Math.max(...xs)-Math.min(...xs),h:Math.max(...ys)-Math.min(...ys)};}
export function inside(p,x,y){let yes=false;for(let i=0,j=p.length-1;i<p.length;j=i++){const a=p[i],b=p[j];if((a[1]>y)!==(b[1]>y)&&x<(b[0]-a[0])*(y-a[1])/(b[1]-a[1])+a[0])yes=!yes;}return yes;}
export function validateOutline(p){
 geoFail(Array.isArray(p)&&p.length>=4&&p.length<=64&&p.every(v=>Array.isArray(v)&&v.length===2&&v.every(n=>Number.isFinite(n)&&Math.abs(n)<=250)),'轮廓必须是 4–64 个有限坐标顶点。');
 const edges=p.map((a,i)=>{const b=p[(i+1)%p.length];geoFail((geoNear(a[0],b[0])&&!geoNear(a[1],b[1]))||(!geoNear(a[0],b[0])&&geoNear(a[1],b[1])),'目前支持直角轮廓，不能有零长度或斜边。');return{x0:Math.min(a[0],b[0]),x1:Math.max(a[0],b[0]),y0:Math.min(a[1],b[1]),y1:Math.max(a[1],b[1])};});
 for(let i=0;i<edges.length;i++)for(let j=i+1;j<edges.length;j++){
  const a=edges[i],b=edges[j],dx=Math.min(a.x1,b.x1)-Math.max(a.x0,b.x0),dy=Math.min(a.y1,b.y1)-Math.max(a.y0,b.y0);
  if(j===i+1||(i===0&&j===edges.length-1))geoFail(!(dx>GEO_EPS||dy>GEO_EPS),'轮廓不能沿原边折返。');
  else geoFail(dx< -GEO_EPS||dy< -GEO_EPS,'轮廓不能自交或仅在一个点相接。');
 }
 geoFail(area(p)>GEO_EPS,'轮廓面积为空。');return p;
}
function grid(polygons,predicate){
 const xs=[...new Set(polygons.flatMap(p=>p.map(v=>v[0])))].sort((a,b)=>a-b),ys=[...new Set(polygons.flatMap(p=>p.map(v=>v[1])))].sort((a,b)=>a-b);
 geoFail((xs.length-1)*(ys.length-1)<=4096,'轮廓组合超出 4096 单元预算，请减少参与的框或分步合并。');
 const cells=new Set();
 for(let j=0;j<ys.length-1;j++)for(let i=0;i<xs.length-1;i++)if(predicate(polygons.map(p=>inside(p,(xs[i]+xs[i+1])/2,(ys[j]+ys[j+1])/2))))cells.add(`${i},${j}`);
 return{xs,ys,cells};
}
export function decompose(p){
 validateOutline(p);const{xs,ys,cells}=grid([p],v=>v[0]),rects=[];
 for(let j=0;j<ys.length-1;j++){
  let start=null;
  for(let i=0;i<xs.length;i++){
   if(cells.has(`${i},${j}`)){if(start===null)start=xs[i];}
   else if(start!==null){const old=rects.find(r=>r.x===start&&r.x+r.w===xs[i]&&geoNear(r.y+r.h,ys[j]));if(old)old.h=ys[j+1]-old.y;else rects.push({x:start,y:ys[j],w:xs[i]-start,h:ys[j+1]-ys[j]});start=null;}
  }
 }
 geoFail(rects.length<=32,'一个房间最多分解为 32 片地板。');return rects;
}
export function roomEdges(r){
 const p=roomOutline(r),positive=signedArea(p)>0;
 return p.map((a,i)=>{const b=p[(i+1)%p.length],vertical=geoNear(a[0],b[0]);let side=vertical?(b[1]>a[1]?'east':'west'):(b[0]>a[0]?'north':'south');if(!positive)side={east:'west',west:'east',north:'south',south:'north'}[side];return{vertical,line:vertical?a[0]:a[1],lo:Math.min(a[vertical?1:0],b[vertical?1:0]),hi:Math.max(a[vertical?1:0],b[vertical?1:0]),side,edgeIndex:i};});
}
export function overlaps(a,b){if(a.levelId&&b.levelId&&a.levelId!==b.levelId)return false;const ap=a.outline?decompose(a.outline):[a],bp=b.outline?decompose(b.outline):[b];return ap.some(r=>bp.some(s=>Math.min(r.x+r.w,s.x+s.w)-Math.max(r.x,s.x)>GEO_EPS&&Math.min(r.y+r.h,s.y+s.h)-Math.max(r.y,s.y)>GEO_EPS));}
export function booleanOutline(rooms,operation){
 geoFail(rooms.length>=2&&rooms.length<=8,'请选择 2–8 个空间；第一个选中的是主体。');
 geoFail(['union','intersection','difference'].includes(operation),'未知的图形操作。');
 const polygons=rooms.map(r=>validateOutline(roomOutline(r))),{xs,ys,cells}=grid(polygons,v=>operation==='union'?v.some(Boolean):operation==='intersection'?v.every(Boolean):v[0]&&!v.slice(1).some(Boolean));
 geoFail(cells.size,'运算结果为空：框没有重叠，或主体被全部扣除。');
 geoFail(cellComponents(cells).length===1,'结果分成不相连的几块（只碰角也不算相连）；请调整框，未自动补地板。');
 return traceCellOutline(xs,ys,cells);
}
function cellComponents(cells){
 const remaining=new Set(cells),groups=[];
 while(remaining.size){const queue=[remaining.values().next().value];remaining.delete(queue[0]);
  for(let n=0;n<queue.length;n++){const[i,j]=queue[n].split(',').map(Number);for(const[x,y]of[[i-1,j],[i+1,j],[i,j-1],[i,j+1]]){const k=`${x},${y}`;if(remaining.delete(k))queue.push(k);}}
  groups.push(new Set(queue));
 }return groups;
}
// Same exact union kernel as Boolean editing, but keeps disconnected footprints
// separate. Never fills gaps/courtyards with the union's bounding rectangle.
export function unionRoomOutlines(rooms){
 geoFail(rooms.length>=1&&rooms.length<=24,'继承范围需要 1–24 个空间。');
 const {xs,ys,cells}=grid(rooms.map(r=>validateOutline(roomOutline(r))),v=>v.some(Boolean));
 return cellComponents(cells).map(group=>traceCellOutline(xs,ys,group));
}
function traceCellOutline(xs,ys,cells){
 const edges=new Map(),key=p=>p.join(',');
 function add(a,b){const reverse=`${key(b)}|${key(a)}`;if(edges.has(reverse))edges.delete(reverse);else edges.set(`${key(a)}|${key(b)}`,[a,b]);}
 for(const cell of cells){const[i,j]=cell.split(',').map(Number),a=[i,j],b=[i+1,j],c=[i+1,j+1],d=[i,j+1];add(a,b);add(b,c);add(c,d);add(d,a);}
 const outgoing=new Map();for(const[a,b]of edges.values()){geoFail(!outgoing.has(key(a)),'轮廓仅在角点相接，不能合成一个简单房间。');outgoing.set(key(a),b);}
 const start=edges.values().next().value[0],loop=[],visited=new Set();let p=start;
 do{const k=key(p);geoFail(outgoing.has(k)&&!visited.has(k),'轮廓未闭合。');visited.add(k);loop.push([xs[p[0]],ys[p[1]]]);p=outgoing.get(k);}while(key(p)!==key(start));
 geoFail(visited.size===edges.size,'结果包含内部洞：当前房间格式尚不支持洞，请从边缘扣除形成凹口。');
 const simple=loop.filter((p,i)=>{const a=loop[(i+loop.length-1)%loop.length],b=loop[(i+1)%loop.length];return !((geoNear(a[0],p[0])&&geoNear(p[0],b[0]))||(geoNear(a[1],p[1])&&geoNear(p[1],b[1])));});
 return validateOutline(simple);
}
export const SCHEMA = 'ai.native.room_sketch.v0.1';
export const POLYGON_SCHEMA = 'ai.native.room_sketch.v0.2';
export const PARTITION_SCHEMA = 'ai.native.room_sketch.v0.3';
export const DRAWN_WALL_SCHEMA = 'ai.native.room_sketch.v0.4';
export const clone = x => JSON.parse(JSON.stringify(x));
const EPS = 0.0001;
// Freehand room boxes often leave a tiny corner sliver where two spaces only
// graze each other.  It is not a usable wall/portal interface and must not
// become a topology edge.  This is an authoring classification threshold,
// not a Runtime collision or walkability tolerance.
const MIN_STRUCTURAL_CONTACT = 0.4;
const sides = ['north', 'east', 'south', 'west'];
const opposite = {north:'south', south:'north', east:'west', west:'east'};
const pair = (a,b) => [a,b].sort().join('|');
const finite = n => typeof n === 'number' && Number.isFinite(n);
export function emptyDocument() {
  return {schema:SCHEMA, id:'room-sketch', revision:0, units:'meters', rooms:[], doors:[], startRoomId:null, goalRoomId:null, history:[]};
}
export function parseDocument(text) {
  if (text.length > 2_000_000) throw Error('文件超过 2 MB，未载入。');
  const d = JSON.parse(text);
  if(isVertical(d))return parseVertical(d);
  if(d.rooms?.some(r=>r.environment!==undefined||r.siteLayout!==undefined))throw Error('室内外空间需要 v0.6，场地配方需要 v0.7，不能静默降级。');
  if(d.levels!==undefined||d.verticalConnections!==undefined||d.floorVoids!==undefined)throw Error('多层空间必须使用 v0.5，不能按旧版单层格式导入。');
  if(Array.isArray(d.rooms)&&d.rooms.some(r=>r?.levelId!==undefined))throw Error('房间楼层身份必须使用 v0.5，不能混入旧版单层草图。');
  if (![SCHEMA,POLYGON_SCHEMA,PARTITION_SCHEMA,DRAWN_WALL_SCHEMA].includes(d.schema) || d.units !== 'meters' || !Array.isArray(d.rooms) || !Array.isArray(d.doors) || !Array.isArray(d.history)) throw Error('不是受支持的房间草图文件。');
  if (d.rooms.length > 24 || d.doors.length > 48 || d.history.length > 200) throw Error('超过原型预算：24 房间 / 48 门 / 200 条近期操作。');
  if (!Number.isSafeInteger(d.revision) || d.revision < 0) throw Error('修订号无效。');
  if (typeof d.id !== 'string' || !/^[a-z][a-z0-9-]{0,63}$/.test(d.id)) throw Error('文档 ID 无效。');
  const ids = new Set();
  for (const r of d.rooms) {
    if (typeof r.id !== 'string' || !/^r-[a-z0-9-]{1,48}$/.test(r.id) || ids.has(r.id)) throw Error('房间 ID 无效或重复。');
    ids.add(r.id);
    if (![r.x,r.y,r.w,r.h].every(finite) || Math.max(Math.abs(r.x),Math.abs(r.y)) > 200 || r.w < 2 || r.h < 2 || r.w > 50 || r.h > 50) throw Error('房间范围无效（边长 2–50 m，坐标 ±200 m）。');
    if (typeof r.name !== 'string' || r.name.length > 60 || typeof r.purpose !== 'string' || r.purpose.length > 200) throw Error('房间名称或用途无效。');
    validateInteriorSelection(r);
    if(r.outline){if(![POLYGON_SCHEMA,PARTITION_SCHEMA,DRAWN_WALL_SCHEMA].includes(d.schema))throw Error('非矩形轮廓必须使用 v0.2 或更新版，旧工具不能降级为矩形。');validateOutline(r.outline);const b=bounds(r.outline);if(['x','y','w','h'].some(k=>Math.abs(b[k]-r[k])>EPS))throw Error('轮廓与包围框不一致。');decompose(r.outline);}
    if(r.partition){if(![PARTITION_SCHEMA,DRAWN_WALL_SCHEMA].includes(d.schema))throw Error('内部隔墙需要 v0.3 或更新版，禁止旧工具静默丢弃隔墙。');validatePartition(r.partition);}
    if(r.partitions!==undefined){
      if(d.schema!==DRAWN_WALL_SCHEMA||!Array.isArray(r.partitions))throw Error('画线隔墙需要 v0.4，禁止旧工具静默丢弃多面墙。');
      const wallIds=new Set(r.partition?[r.partition.id]:[]);
      for(const w of r.partitions){validateDrawnWall(w);if(wallIds.has(w.id))throw Error('隔墙 ID 重复。');wallIds.add(w.id);}
    }
  }
  const doorIds = new Set();
  for (const p of d.doors) {
    if (typeof p.id !== 'string' || !/^d-[a-z0-9-]{1,48}$/.test(p.id) || doorIds.has(p.id)) throw Error('门 ID 无效或重复。');
    doorIds.add(p.id);
    if (!ids.has(p.roomId) || (p.otherRoomId !== null && (!ids.has(p.otherRoomId) || p.otherRoomId === p.roomId)) || !sides.includes(p.side) || !finite(p.at) || p.at < 0 || p.at > 1 || !finite(p.width) || p.width < .1 || p.width > 10) throw Error('门绑定或宽度无效。');
    const owner=d.rooms.find(r=>r.id===p.roomId);
    if(owner.outline&&(!Number.isInteger(p.edgeIndex)||roomEdges(owner)[p.edgeIndex]?.side!==p.side))throw Error('多边形的门必须绑定真实轮廓边，不能使用包围框。');
  }
  for (const key of ['startRoomId','goalRoomId']) if (d[key] !== null && !ids.has(d[key])) throw Error('起点/目标引用了不存在的房间。');
  // History is authoring metadata, never commands to execute on import.
  for (const e of d.history) if (!e || typeof e.kind !== 'string' || e.kind.length > 80 || !Number.isSafeInteger(e.revision)) throw Error('操作记录无效。');
  return clone(d);
}
export function edge(r, side, edgeIndex) {
  if(r.outline){const e=roomEdges(r).find(e=>e.side===side&&(edgeIndex===undefined||e.edgeIndex===edgeIndex));if(!e)throw Error('门所在的轮廓边已不存在。');return e;}
  const vertical = side === 'east' || side === 'west';
  return {vertical, line:vertical ? r.x+(side==='east'?r.w:0) : r.y+(side==='south'?r.h:0), lo:vertical?r.y:r.x, hi:vertical?r.y+r.h:r.x+r.w};
}
export function contact(a,b) {
  return contactsBetween(a,b)[0]||null;
}
export function contactsBetween(a,b) {
  if(a.levelId&&b.levelId&&a.levelId!==b.levelId)return [];
  const result=[];
  for (const x of roomEdges(a)) for(const y of roomEdges(b)) {
    if(y.side!==opposite[x.side])continue;
    const lo=Math.max(x.lo,y.lo), hi=Math.min(x.hi,y.hi);
    if (Math.abs(x.line-y.line)<EPS && hi-lo>=MIN_STRUCTURAL_CONTACT-EPS) result.push({...x,lo,hi,otherSide:y.side,a:a.id,b:b.id});
  }
  return result;
}
export function doorGeometry(d,p) {
  const r=d.rooms.find(r=>r.id===p.roomId); if (!r) return null;
  const e=edge(r,p.side,p.edgeIndex), center=e.lo+(e.hi-e.lo)*p.at;
  return {...e,center,lo:center-p.width/2,hi:center+p.width/2,x:e.vertical?e.line:center,y:e.vertical?center:e.line};
}
export function makeDoor(d, roomId, side, at, id, edgeIndex) {
  const r=d.rooms.find(r=>r.id===roomId), e=edge(r,side,edgeIndex), center=e.lo+(e.hi-e.lo)*at;
  const neighbours=d.rooms.filter(b=>b.id!==roomId).filter(b=>contactsBetween(r,b).some(c=>c.side===side&&Math.abs(c.line-e.line)<EPS&&center>c.lo&&center<c.hi));
  return {id,roomId,side,at,width:1.6,otherRoomId:neighbours.length===1?neighbours[0].id:null,...(r.outline?{edgeIndex:e.edgeIndex}:{})};
}
export function nearestEdge(r,p) {
  const candidates=roomEdges(r).map(e=>{const v=e.vertical?p.y:p.x;return {side:e.side,edgeIndex:e.edgeIndex,distance:Math.hypot((e.vertical?p.x:p.y)-e.line,Math.max(e.lo-v,0,v-e.hi)),at:Math.max(0,Math.min(1,(v-e.lo)/(e.hi-e.lo)))};});
  return candidates.sort((a,b)=>a.distance-b.distance)[0];
}
export function snapRoom(r,others,threshold=.3,resize=false) {
 if(r.levelId)others=others.filter(p=>p.levelId===r.levelId);
  const out={...r};
  for (const axis of ['x','y']) {
    const size=axis==='x'?'w':'h'; let best=threshold,delta=0;
    const source=resize?[out[axis]+out[size]]:[out[axis],out[axis]+out[size]];
    for (const other of others) for (const target of [other[axis],other[axis]+other[size]]) for (const p of source) {
      const n=target-p;if(Math.abs(n)<best){best=Math.abs(n);delta=n;}
    }
    if(resize)out[size]+=delta;else out[axis]+=delta;
  }
  return out;
}
// Sketch interpretation budget, NOT collision/contact tolerance. The source is
// immutable here; accepted proposals must still pass inspect() and the engine.
export const SKETCH_POLICY = Object.freeze({id:'room-sketch-near-edge.v1',relative:.15,min:.4,max:1.2,postWidth:.22});
const sketchBudget=(a,b=a)=>Math.min(SKETCH_POLICY.max,Math.max(SKETCH_POLICY.min,Math.min(a.w,a.h,b.w,b.h)*SKETCH_POLICY.relative));
function nearbyDoorEdge(a,b,p){
 const x=edge(a,p.side),y=edge(b,opposite[p.side]),budget=sketchBudget(a,b);
 const lo=Math.max(x.lo,y.lo),hi=Math.min(x.hi,y.hi),center=x.lo+(x.hi-x.lo)*p.at;
 const ac=x.vertical?a.x+a.w/2:a.y+a.h/2,bc=x.vertical?b.x+b.w/2:b.y+b.h/2;
 const positive=p.side==='east'||p.side==='south';
 if((positive?bc<=ac:bc>=ac)||Math.abs(x.line-y.line)>budget||hi-lo<EPS||center<lo-budget||center>hi+budget)return null;
 return {roomId:a.id,otherRoomId:b.id,side:p.side,otherSide:opposite[p.side],budget};
}
export function doorConnectionCandidates(d,p){
 const a=d.rooms.find(r=>r.id===p.roomId);if(!a)return [];
 if(d.rooms.some(r=>r.outline)){const g=doorGeometry(d,p);return d.rooms.filter(b=>b.id!==a.id&&contactsBetween(a,b).some(c=>c.side===p.side&&Math.abs(c.line-g.line)<EPS&&g.center>c.lo&&g.center<c.hi)).map(b=>({roomId:a.id,otherRoomId:b.id,side:p.side,otherSide:opposite[p.side],budget:0}));}
 return d.rooms.filter(r=>r.id!==a.id&&(!a.levelId||a.levelId===r.levelId)).map(b=>nearbyDoorEdge(a,b,p)).filter(Boolean);
}
// Only propose merges of genuinely overlapping openings on the same wall and
// with the same unambiguous destination. Adjacency alone is not duplication.
export function overlappingDoorGroups(d){
 const entries=d.doors.map(p=>{
  const candidates=doorConnectionCandidates(d,p).filter(c=>!p.otherRoomId||c.otherRoomId===p.otherRoomId);
  return candidates.length===1?{p,g:doorGeometry(d,p),key:pair(p.roomId,candidates[0].otherRoomId),otherRoomId:candidates[0].otherRoomId}:null;
 }).filter(Boolean),visited=new Set(),groups=[];
 const overlaps=(a,b)=>a.key===b.key&&a.g.vertical===b.g.vertical&&Math.abs(a.g.line-b.g.line)<EPS&&Math.min(a.g.hi,b.g.hi)-Math.max(a.g.lo,b.g.lo)>EPS;
 for(const first of entries){
  if(visited.has(first.p.id))continue;
  const members=[first];visited.add(first.p.id);
  for(let i=0;i<members.length;i++)for(const e of entries)if(!visited.has(e.p.id)&&overlaps(members[i],e)){members.push(e);visited.add(e.p.id);}
  if(members.length<2)continue;
  const lo=Math.min(...members.map(e=>e.g.lo)),hi=Math.max(...members.map(e=>e.g.hi));
  const e=edge(d.rooms.find(r=>r.id===first.p.roomId),first.p.side,first.p.edgeIndex);
  const after={...clone(first.p),at:((lo+hi)/2-e.lo)/(e.hi-e.lo),width:hi-lo};
  // Merging does not also accept a suggested destination or move the opening.
  groups.push({doorIds:members.map(e=>e.p.id),roomIds:[first.p.roomId,first.otherRoomId],keeperId:first.p.id,
   opening:{vertical:first.g.vertical,line:first.g.line,lo,hi,width:hi-lo},after,
   canMerge:after.width<=10&&after.at>=0&&after.at<=1});
 }
 return groups;
}
export function mergeOverlappingDoors(d){
 const groups=overlappingDoorGroups(d);
 if(!groups.length||groups.some(g=>!g.canMerge))throw Error('没有可合并的重复门，或开口并集超出当前预算；没有修改原图。');
 const proposed=clone(d);
 for(const g of groups){
  const removed=new Set(g.doorIds.filter(id=>id!==g.keeperId));
  proposed.doors=proposed.doors.filter(p=>!removed.has(p.id)).map(p=>p.id===g.keeperId?clone(g.after):p);
 }
 return {proposed:parseDocument(JSON.stringify(proposed)),groups,sourceRevision:d.revision};
}
export function doorPlacementDecision(d,roomId,side,at,id,edgeIndex){
 const door=makeDoor(d,roomId,side,at,id,edgeIndex);
 const group=overlappingDoorGroups({...d,doors:[...d.doors,door]}).find(g=>g.doorIds.includes(id));
 // Selecting is safe even when an old group still needs the designer's merge
 // decision. Never increase width, delete a door, or create a duplicate on click.
 return group?{kind:'select_existing',doorId:group.doorIds.find(x=>x!==id)}:{kind:'create',door};
}
export function interpretSketch(d){
 if(isVertical(d))return interpretVertical(d);
 const proposed=clone(d),issues=[],links=[],changes=[];
 // Never run the legacy rectangular line solver on a concave boundary.
 if(d.rooms.some(r=>r.outline))return{policyId:'room-sketch-exact-outline.v1',sourceRevision:d.revision,proposed,changes,issues,canApply:false,requiresAcceptance:false};
 const rooms=new Map(d.rooms.map(r=>[r.id,r]));
 const note=(code,text,ids=[])=>issues.push({code,text,ids,kind:'question'});
 for(const p of d.doors){
  const a=rooms.get(p.roomId);if(!a)continue;
  // An existing identity is authoritative. Never rebind to a closer third room.
  const candidates=(p.otherRoomId?[rooms.get(p.otherRoomId)]:d.rooms.filter(r=>r.id!==p.roomId)).filter(Boolean).map(b=>nearbyDoorEdge(a,b,p)).filter(Boolean);
  if(candidates.length===1)links.push({...candidates[0],doorId:p.id});
  else if(candidates.length>1)note('ambiguous_door','这扇门附近有多个空间，请在门属性里选择要连接哪个；不会替你猜。',[p.id,...candidates.map(c=>c.otherRoomId)]);
  else note('door_needs_context',p.otherRoomId?'原来连接的房间已经离得较远，保留原绑定；可补画走廊或重新指定连接。':'这扇门附近还没有明确的另一空间；可补画走廊，或之后定义外部入口。',[p.id]);
 }
 // Solve shared boundary lines together; do not repeatedly shove whole rooms.
 const parents=new Map(),values=new Map();
 for(const r of d.rooms)for(const side of sides){const key=r.id+':'+side;parents.set(key,key);values.set(key,edge(r,side).line);}
 const root=k=>{while(parents.get(k)!==k)k=parents.get(k);return k;};
 const join=(a,b)=>{const x=root(a),y=root(b);if(x!==y)parents.set(y,x);};
 for(let i=0;i<d.rooms.length;i++)for(let j=i+1;j<d.rooms.length;j++){
  const c=contact(d.rooms[i],d.rooms[j]);if(c)join(c.a+':'+c.side,c.b+':'+c.otherSide);
 }
 for(const l of links)join(l.roomId+':'+l.side,l.otherRoomId+':'+l.otherSide);
 const groups=new Map();for(const[k,v]of values){const id=root(k);if(!groups.has(id))groups.set(id,[]);groups.get(id).push(v);}
 const line=k=>{const g=groups.get(root(k));return g.reduce((a,b)=>a+b,0)/g.length;};
 let safe=true;
 for(const r of proposed.rooms){
  const original=rooms.get(r.id),q={west:line(r.id+':west'),east:line(r.id+':east'),north:line(r.id+':north'),south:line(r.id+':south')};
  const shift=Math.max(...sides.map(s=>Math.abs(q[s]-edge(original,s).line)));
  if(shift>sketchBudget(original)+EPS||q.east-q.west<2||q.south-q.north<2||q.east-q.west>50||q.south-q.north>50||Math.abs(q.west)>200||Math.abs(q.north)>200){
   safe=false;note('alignment_conflict','这些连接不能通过小幅整理同时成立，需要确认空间关系；没有移动原图。',[r.id]);continue;
  }
  if(shift>EPS)Object.assign(r,{x:q.west,y:q.north,w:q.east-q.west,h:q.south-q.north});
 }
 for(const l of links){
  const p=proposed.doors.find(p=>p.id===l.doorId),a=proposed.rooms.find(r=>r.id===p.roomId),b=proposed.rooms.find(r=>r.id===l.otherRoomId),c=contact(a,b);
  if(!c||c.side!==p.side){safe=false;note('alignment_conflict','整理后这条连接仍有矛盾，请确认房间关系。',[p.id]);continue;}
  p.otherRoomId=l.otherRoomId;
  const e=edge(a,p.side),g=doorGeometry(proposed,p),margin=p.width/2+SKETCH_POLICY.postWidth;
  if(c.hi-c.lo<2*margin-EPS)continue; // Still rejected by strict inspect; never shrink the door.
  const target=Math.max(c.lo+margin,Math.min(c.hi-margin,g.center)),shift=Math.abs(target-g.center);
  if(shift>EPS&&shift<=l.budget+EPS)p.at=(target-e.lo)/(e.hi-e.lo);
 }
 // Solving one pair must not introduce an unrequested physical neighbour.
 const intended=new Set(links.map(l=>pair(l.roomId,l.otherRoomId)));
 for(let i=0;i<d.rooms.length;i++)for(let j=i+1;j<d.rooms.length;j++){
  const a=d.rooms[i],b=d.rooms[j],x=proposed.rooms[i],y=proposed.rooms[j],key=pair(a.id,b.id);
  const before=contact(a,b),after=contact(x,y);
  const overlap=(r,s)=>Math.min(r.x+r.w,s.x+s.w)-Math.max(r.x,s.x)>EPS&&Math.min(r.y+r.h,s.y+s.h)-Math.max(r.y,s.y)>EPS;
  if((after&&!before&&!intended.has(key))||(before&&!after)||(!overlap(a,b)&&overlap(x,y))){safe=false;note('alignment_side_effect','整理会改变未选定的相邻关系，请先确认这一处，不自动制造捷径。',[a.id,b.id]);}
 }
 for(const collection of ['rooms','doors'])for(let i=0;i<d[collection].length;i++){
  const before=d[collection][i],after=proposed[collection][i];
  if(JSON.stringify(before)!==JSON.stringify(after))changes.push({collection,id:before.id,before:clone(before),after:clone(after)});
 }
 return {policyId:SKETCH_POLICY.id,sourceRevision:d.revision,proposed,changes,issues,canApply:safe&&changes.length>0,requiresAcceptance:changes.length>0};
}
export function authoringAssessment(d){
 if(isVertical(d))return assessVertical(d);
 const interpretation=interpretSketch(d),checks=inspect(interpretation.canApply?interpretation.proposed:d);
 const findings=[...interpretation.issues,...checks.findings.filter(f=>!(['door_unbound','door_detached'].includes(f.code)&&interpretation.issues.some(i=>i.ids.includes(f.ids[0]))))];
 const duplicateDoorGroups=overlappingDoorGroups(d);
 if(duplicateDoorGroups.length)findings.unshift({code:'overlapping_doors_need_confirmation',kind:'question',ids:duplicateDoorGroups.flatMap(g=>g.doorIds),text:`发现 ${duplicateDoorGroups.length} 组重叠门标记；若是重复点击，可在下方确认合并。若是独立门，请挪开；未自动删除。`});
 if(interpretation.canApply)findings.unshift({code:'alignment_proposed',kind:'proposal',ids:interpretation.changes.map(c=>c.id),text:`已理解附近的连接；可自动整理 ${interpretation.changes.filter(c=>c.collection==='rooms').length} 个房间边界和 ${interpretation.changes.filter(c=>c.collection==='doors').length} 扇门。橙色为建议，原图还没改。`});
 return {findings,interpretation,duplicateDoorGroups,eligible:!findings.length};
}
export function inspect(d,{requireGoal=false}={}) {
  if(isVertical(d))return inspectVertical(d,{requireGoal});
  const findings=[],contacts=[],validDoors=[], add=(code,text,ids=[],kind='error')=>findings.push({code,text,ids,kind});
  if(!d.rooms.length)add('no_rooms','先拖出一个房间框。');
  for(let i=0;i<d.rooms.length;i++)for(let j=i+1;j<d.rooms.length;j++){
    const a=d.rooms[i],b=d.rooms[j];
    if(overlaps(a,b))add('room_overlap',`${a.name} 与 ${b.name} 重叠；可选择两个框合并，或调整范围。`,[a.id,b.id]);
    contacts.push(...contactsBetween(a,b));
  }
  const used=new Set();
  for(const p of d.doors){
    const r=d.rooms.find(r=>r.id===p.roomId),b=d.rooms.find(r=>r.id===p.otherRoomId),g=doorGeometry(d,p),c=b&&contactsBetween(r,b).find(c=>c.side===p.side&&Math.abs(c.line-g.line)<EPS&&g.center>=c.lo&&g.center<=c.hi);
    if(!b){add('door_unbound','这扇门未连接另一个房间。首版请补画走廊或相邻房间；外墙入口暂未接通构造。',[p.id]);continue;}
    if(!c||c.side!==p.side){add('door_detached','移动房间后原门连接已断开，请恢复贴边或重新放门。',[p.id,r.id,b.id]);continue;}
    if(p.width<1.25-EPS){add('door_narrow','门净宽不足 1.25 m 的原型预检值；最终仍以原生 Calibration 为准。',[p.id]);continue;}
    if(g.lo-.22<c.lo-EPS||g.hi+.22>c.hi+EPS){add('door_corner','门洞和两侧门柱超出共享墙段，请沿边挪开或扩大空间。',[p.id]);continue;}
    const key=pair(r.id,b.id);if(used.has(key)){add('multiple_doors_unsupported','原型暂不支持同一对房间设置多扇门，未合并或丢弃你的门。',[p.id],'unsupported');continue;}
    used.add(key);validDoors.push(p);
  }
  for(const c of contacts)if(!used.has(pair(c.a,c.b)))add('sealed_adjacency_unsupported','贴邻但无门：图中保持隔墙。当前构造后端尚未接通此类封闭接口，禁止导出成敞口。',[c.a,c.b],'unsupported');
  if(d.rooms.length>1){
    const reached=new Set([d.rooms[0].id]);for(let n=0;n<d.rooms.length;n++)for(const p of validDoors){if(reached.has(p.roomId))reached.add(p.otherRoomId);if(reached.has(p.otherRoomId))reached.add(p.roomId);}
    if(reached.size!==d.rooms.length)add('rooms_disconnected','仍有空间无法通过已选门到达；房间贴边不等于连通。',d.rooms.filter(r=>!reached.has(r.id)).map(r=>r.id));
  }
  if(!d.startRoomId)add('start_required','请选择起点房间。');
  if(requireGoal&&!d.goalRoomId)add('goal_required','路线测试前请选择目标房间；仅搭建结构不需要目标。');
  for(const r of d.rooms.filter(r=>r.partition))try{partitionLayout(d,r.id);}catch(e){add('partition_clearance',r.name+'：'+e.message,[r.id]);}
  for(const r of d.rooms)for(const w of r.partitions??[])try{drawnWallLayout(d,r.id,w.id);}catch(e){add('drawn_wall_clearance',r.name+'：'+e.message,[r.id,w.id]);}
  const counts=new Map();for(const c of contacts){const k=pair(c.a,c.b);counts.set(k,(counts.get(k)||0)+1);}for(const[k,n]of counts)if(n>1)add('multiple_interfaces_unsupported','两个空间共享多段墙：当前构造适配器不能保证每段独立封闭；请调整或合并空间，未导出成敞口。',k.split('|'),'unsupported');
  return {findings,contacts,validDoors,eligible:findings.length===0};
}
export function designGraph(d) {
  parseDocument(JSON.stringify(d));
  const checks=authoringAssessment(d),r=checks.interpretation;
  return {schema:'ai.native.room_sketch_design_graph.v0.1',source:{schema:d.schema,documentId:d.id,revision:d.revision,kind:'structured_room_canvas'},
    spaces:d.rooms.map(r=>({id:r.id,name:r.name,purpose:r.purpose,...(r.environment?{environment:r.environment}:{}),...(r.siteLayout?{siteLayout:r.siteLayout}:{}),sketchBounds:{x:r.x,y:r.y,width:r.w,depth:r.h},...(r.outline?{outline:clone(r.outline)}:{}),...(r.partition?{partition:clone(r.partition)}:{}),...(r.partitions?{partitions:clone(r.partitions)}:{}),intentOwner:'developer'})),
    portals:clone(d.doors),...(isVertical(d)?{levels:clone(d.levels),verticalConnections:clone(d.verticalConnections),floorVoids:clone(d.floorVoids),spaceLevels:d.rooms.map(r=>({roomId:r.id,levelId:r.levelId})),nativeCompilationStatus:'vertical_runtime_lowering_pending'}:{}),startRoomId:d.startRoomId,goalRoomId:d.goalRoomId,findings:checks.findings,
    routeTestGoalStatus:d.goalRoomId?'specified_not_runtime_verified':'not_specified_not_required_for_construction',
    interpretation:{policyId:r.policyId,sourceRevision:r.sourceRevision,requiresAcceptance:r.requiresAcceptance,canApply:r.canApply,changes:r.changes,proposedSpaces:r.proposed.rooms,proposedPortals:r.proposed.doors},
    doorMergeProposal:{requiresAcceptance:checks.duplicateDoorGroups.length>0,groups:checks.duplicateDoorGroups},
    status:checks.eligible?'authoring_ready_pending_native':'authoring_blocked',runtimeVerified:false,actorPlaytestAuthorized:false};
}
export function constructionPlan(d,calibration=null) {
  if(isVertical(d))throw Error('vertical_runtime_lowering_pending：多层草图已保留，原生多层外壳/开洞/整图验证尚未接通；未压成单层，也未授权 Runtime。');
  const plan=baseConstructionPlan(d);
  if(d.rooms.some(r=>r.partition||r.partitions?.length)){
    if(!calibration)throw Error('隔墙搭建需要项目 Calibration；草图可保存，导入时由安装器提供。');
    const layouts=d.rooms.filter(r=>r.partition).map(r=>partitionLayout(d,r.id,calibration));
    for(const v of layouts)plan.parts.push({partId:v.obstaclePartId,relation:'support_on_top',anchorPartId:v.supportPartId,semanticRole:'secondary_space_partition',colorRole:'prop_wood',size:v.axis==='x'?[v.length,v.height,v.thickness]:[v.thickness,v.height,v.length],collisionPolicy:'solid',traversalRole:'obstacle'});
    for(const room of d.rooms)for(const wall of room.partitions??[]){
      const v=drawnWallLayout(d,room.id,wall.id,calibration),floor=plan.parts.find(p=>p.partId===v.supportPartId);
      // Existing relative relation supports yaw. Height is derived from support
      // thickness, not a caller world Y. Exact authored line never gets auto-centred.
      const assembly=partitionAssembly(room,wall,v,floor);plan.parts.push(...assembly.parts);
      if(assembly.modules){v.modules=assembly.modules;v.obstaclePartIds=assembly.parts.filter(p=>p.collisionPolicy==='solid').map(p=>p.partId);v.occupancyRole='group_envelope_not_single_collider';}
      const {roomId,partitionId,kind,source,height,thickness}=assembly.design;
      (plan.partitionDesigns??=[]).push({roomId,partitionId,kind,source,height,thickness});
      layouts.push(v);
    }
    plan.secondarySpaceBindings=layouts;
  }
  return plan;
}
function baseConstructionPlan(d) {
  const graph=designGraph(d);if(graph.findings.length)throw Error(graph.findings.map(x=>x.text).join('\n'));
  if(d.rooms.some(r=>r.outline))return polygonConstructionPlan(d);
  const check=inspect(d),rooms=new Map(d.rooms.map(r=>[r.id,r])),order=[d.startRoomId],parents=new Map();
  for(let i=0;i<order.length;i++)for(const c of check.contacts){
    const next=c.a===order[i]?c.b:c.b===order[i]?c.a:null;
    if(next&&!order.includes(next)){parents.set(next,order[i]);order.push(next);}
  }
  const center=r=>[r.x+r.w/2,r.y+r.h/2];
  const parts=order.map((id,i)=>{
    const r=rooms.get(id),p={partId:id,relation:'seed',semanticRole:'indoor_space',colorRole:'walkable_floor',size:[r.w,.4,r.h],collisionPolicy:'solid',traversalRole:'support'};
    if(i){const a=rooms.get(parents.get(id)),c=contact(a,r),x=center(a),y=center(r);p.anchorPartId=a.id;p.relation={east:'attach_positive_x',west:'attach_negative_x',south:'attach_negative_z',north:'attach_positive_z'}[c.side];p.offset=c.vertical?[0,0,x[1]-y[1]]:[y[0]-x[0],0,0];}
    return p;
  });
  const contracts=check.contacts.map((c,i)=>({contractId:`link-${i}`,relation:'walkable_connected',fromPartId:c.a,toPartId:c.b,maxGap:.035,maxHeightDelta:.01,minLateralOverlap:1.25}));
  const placements=d.doors.map(p=>{
    const r=rooms.get(p.roomId),e=edge(r,p.side),c=check.contacts.find(c=>pair(c.a,c.b)===pair(p.roomId,p.otherRoomId));
    const canvasRatio=((e.vertical?r.h:r.w)*p.at-(c.lo-e.lo))/(c.hi-c.lo);
    // Native ratios run from world-min to world-max. Canvas Y runs toward -Z,
    // so reverse only the tangent of east/west walls, including partial seams.
    return {contractId:contracts.find(x=>pair(x.fromPartId,x.toPartId)===pair(p.roomId,p.otherRoomId)).contractId,positionRatio:e.vertical?1-canvasRatio:canvasRatio,clearWidth:p.width};
  });
  return {schema:'ai.native.construction_plan.v1',planId:'room-sketch-draft',planKind:'level_blockout',themeId:'theme.masonry_fortified.v0.1',briefId:d.id,designIntent:'Developer room boxes and paired edge portals. No automatic layout changes.',coordinateFrame:{schema:'ai.native.room_sketch_coordinate_frame.v1',canvasRight:'+X',canvasDown:'+Y',worldRight:'+X',worldUp:'+Y',canvasDownMapsTo:'-Z',canvasUpMapsTo:'+Z',topViewCamera:'from_-Z_toward_+Z',handedness:'left',worldUnitsPerMeter:1},origin:[0,.2,0],boundaryMode:'closed',parts,...(contracts.length?{spatialContracts:contracts}:{}),
    topologyContracts:[{contractId:'whole-sketch',relation:'walkable_surface_set_connected',partIds:order,maxGap:.035,maxHeightDelta:.01,minLateralOverlap:1.25}],
    boundaryPrograms:[{programId:'sketch-shell',relation:'synthesize_closed_boundary_from_walkable_union',supportPartIds:order,partIdPrefix:'sketch-wall',semanticRole:'site_enclosure',colorRole:'structural_wall',collisionPolicy:'solid',wallHeight:4,wallThickness:.4,minimumWallHeight:3}],
    ...(contracts.length?{buildingAssembly:{boundaryProgramId:'sketch-shell',supportPartIds:order,portalContractIds:contracts.map(c=>c.contractId),portalPlacements:placements,roofThickness:.24,postWidth:.22,clearHeight:3.3,clearWidth:1.6}}:{})};
}
// One atomic authoring operation. External openings are preserved in canvas
// coordinates, or the entire operation fails; never silently discard a door.
export function combineRooms(d,ids,operation){
 if(new Set(ids).size!==ids.length)throw Error('重复的选中房间。');
 const selected=ids.map(id=>d.rooms.find(r=>r.id===id));if(selected.some(r=>!r))throw Error('选中的房间已不存在。');
 if(isVertical(d)&&new Set(selected.map(r=>r.levelId)).size!==1)throw Error('只能合并同一楼层的房间。');
 if(new Set(selected.map(r=>r.environment??'indoor')).size!==1)throw Error('室内和室外不能直接合并；请先明确空间类型。');
 if(new Set(selected.map(r=>r.siteLayout??'')).size!==1)throw Error('不同场地配方不能直接合并；请先明确统一配方。');
 if(isVertical(d)&&d.verticalConnections.some(c=>ids.slice(1).includes(c.from.roomId)||ids.slice(1).includes(c.to.roomId)))throw Error('次要房间绑定了楼梯，请先重新连接，不能随合并丢失端口。');
 const outline=booleanOutline(selected,operation),primary=selected[0],set=new Set(ids),proposed=clone(d);
 const result={...clone(primary),...bounds(outline),outline,booleanSources:selected.map(r=>({id:r.id,name:r.name,purpose:r.purpose})),booleanOperation:operation};
 if(selected.slice(1).some(r=>r.partition||r.partitions?.length))throw Error('被合并的次要房间带有隔墙；请先明确移除或保留在哪个房间，未静默删除。');
 for(const w of result.partitions??[])for(const key of ['start','end']){w[key][0]+=primary.x-result.x;w[key][1]+=primary.y-result.y;}
 proposed.schema=isVertical(d)||[PARTITION_SCHEMA,DRAWN_WALL_SCHEMA].includes(d.schema)?d.schema:POLYGON_SCHEMA;proposed.rooms=proposed.rooms.filter(r=>!set.has(r.id)||r.id===primary.id).map(r=>r.id===primary.id?result:r);
 const removedDoors=[],preservedDoors=[];
 proposed.doors=[];
 for(const p of d.doors){
  if(set.has(p.roomId)&&set.has(p.otherRoomId)){removedDoors.push(p.id);continue;}
  const q=clone(p),g=doorGeometry(d,p);
  if(set.has(q.roomId)){
   const e=roomEdges(result).find(e=>e.side===p.side&&Math.abs(e.line-g.line)<EPS&&g.lo>=e.lo-EPS&&g.hi<=e.hi+EPS);
   if(!e)throw Error(`操作会切掉或移入内部的门「${p.id}」；请先调整这扇对外门，原图未修改。`);
   q.roomId=primary.id;q.edgeIndex=e.edgeIndex;q.at=(g.center-e.lo)/(e.hi-e.lo);
  }
  if(set.has(q.otherRoomId))q.otherRoomId=primary.id;
  if(set.has(p.roomId)||set.has(p.otherRoomId)){
   const owner=proposed.rooms.find(r=>r.id===q.roomId),other=proposed.rooms.find(r=>r.id===q.otherRoomId);
   if(other&&!contactsBetween(owner,other).some(c=>c.side===q.side&&Math.abs(c.line-g.line)<EPS&&g.lo>=c.lo-EPS&&g.hi<=c.hi+EPS))throw Error(`操作会断开门「${p.id}」与另一个房间的连接；原图未修改。`);
   preservedDoors.push(p.id);
  }
  proposed.doors.push(q);
 }
 const reassignedMarkers=[];
 for(const k of ['startRoomId','goalRoomId'])if(set.has(proposed[k])&&proposed[k]!==primary.id){reassignedMarkers.push(k);proposed[k]=primary.id;}
 if(result.partition)partitionLayout(proposed,result.id);
 return{proposed:parseDocument(JSON.stringify(proposed)),primaryId:primary.id,operation,sourceRevision:d.revision,removedDoors,preservedDoors,reassignedMarkers,areaSquareMeters:area(outline),sourceNames:selected.map(r=>r.name)};
}
export function editRoomShape(d,roomId,brush,operation){
 const temp={id:'r-shape-brush',name:operation==='union'?'向外加的部分':'向内挖的部分',purpose:'轮廓编辑笔刷',...brush};
 if(isVertical(d))temp.levelId=d.rooms.find(r=>r.id===roomId)?.levelId;
 if(d.rooms.find(r=>r.id===roomId)?.environment)temp.environment=d.rooms.find(r=>r.id===roomId).environment;
 if(d.rooms.some(r=>r.id===temp.id))throw Error('保留的笔刷 ID 与房间冲突。');
 const source=clone(d);source.rooms.push(temp);
 const result=combineRooms(source,[roomId,temp.id],operation);
 if(result.proposed.rooms.some(r=>r.id!==roomId&&overlaps(r,result.proposed.rooms.find(r=>r.id===roomId))))throw Error('新轮廓与另一个房间重叠；原图未改。需要合并房间时使用多选合并。');
 return result;
}
export function partitionLayout(d,roomId,calibration=null){
 const room=d.rooms.find(r=>r.id===roomId);if(!room?.partition)throw Error('未选择带隔墙的房间。');
 const width=circulationWidth(calibration),required=width.required;
 const protectedAreas=d.doors.filter(p=>p.roomId===roomId||p.otherRoomId===roomId).map(p=>{
  const g=doorGeometry(d,p),n=required+.4;
  return g.vertical?{x:g.line-n,y:g.lo-.22,w:2*n,h:g.hi-g.lo+.44}:{x:g.lo-.22,y:g.line-n,w:g.hi-g.lo+.44,h:2*n};
 });
 const v=solvePartition(floorPatches(d).filter(p=>p.roomId===roomId),room.partition,required,{margin:.4,protectedAreas});
 return {roomId,supportPartId:v.r.id,obstaclePartId:roomId+'-'+room.partition.id,axis:room.partition.axis,height:room.partition.height,thickness:room.partition.thickness,length:v.length,rect:v.rect,minimumDesignWidth:required,minimumPhysicalWidth:width.physical,calibrationSource:width.source,endClearance:v.endClearance,sideClearance:v.sideClearance,routes:v.routes,directProbe:v.directProbe,lineOfSightProbeHeight:Math.min(1.6,room.partition.height*.6),runtimeVerified:false};
}
export function setRoomPartition(d,roomId,partition){
 const next=clone(d),room=next.rooms.find(r=>r.id===roomId);if(!room)throw Error('请先选一个房间。');
 if(partition){validatePartition(partition);if(!isVertical(next)&&next.schema!==DRAWN_WALL_SCHEMA)next.schema=PARTITION_SCHEMA;room.partition=clone(partition);partitionLayout(next,roomId);}else delete room.partition;
 return parseDocument(JSON.stringify(next));
}
export function setDrawnWall(d,roomId,wall,removeId=null){
 const next=clone(d),room=next.rooms.find(r=>r.id===roomId);if(!room)throw Error('请先选一个房间。');
 if(!isVertical(next))next.schema=DRAWN_WALL_SCHEMA;room.partitions??=[];
 if(wall){validateDrawnWall(wall);const index=room.partitions.findIndex(w=>w.id===wall.id);if(index<0)room.partitions.push(clone(wall));else room.partitions[index]=clone(wall);}
 else room.partitions=room.partitions.filter(w=>w.id!==removeId);
 // Preserve even an unfinished/blocked authoring draft; compile rejects it.
 return parseDocument(JSON.stringify(next));
}
export function drawnWallLayout(d,roomId,wallId,calibration=null){
 const room=d.rooms.find(r=>r.id===roomId),authored=room?.partitions?.find(w=>w.id===wallId);if(!authored)throw Error('未选择画线墙。');
 requirePartitionDesign(room,authored);const wall=effectivePartition(room,authored);
 const g=drawnWallGeometry(room,wall),patches=floorPatches(d).filter(p=>p.roomId===roomId),width=circulationWidth(calibration);
 const covered=patches.reduce((n,r)=>n+clippedWallArea(g.polygon,r),0);
 if(covered<g.length*wall.thickness-1e-5)throw Error('画线墙伸出房间或跨过凹口；请拖动墙或端点。草图已保留，不能直接搭建。');
 for(const p of d.doors.filter(p=>p.roomId===roomId||p.otherRoomId===roomId)){
  const door=doorGeometry(d,p),n=width.required+.4;
  const zone=door.vertical?{x:door.line-n,y:door.lo-.22,w:2*n,h:door.hi-door.lo+.44}:{x:door.lo-.22,y:door.line-n,w:door.hi-door.lo+.44,h:2*n};
  if(clippedWallArea(g.polygon,zone)>1e-7)throw Error('画线墙占用了门口保护区；请调整墙，不会自动挪门或移墙。');
 }
 const support=patches.find(r=>g.center[0]>=r.x-EPS&&g.center[0]<=r.x+r.w+EPS&&g.center[1]>=r.y-EPS&&g.center[1]<=r.y+r.h+EPS)||patches[0];
 return {roomId,partitionId:wallId,mechanism:'drawn_wall',supportPartId:support.id,supportCenter:[support.x+support.w/2,support.y+support.h/2],obstaclePartId:roomId+'-'+wallId,
  ...g,height:wall.height,thickness:wall.thickness,minimumPhysicalWidth:width.physical,calibrationSource:width.source,runtimeVerified:false,circulationVerified:false};
}
function interfacePreservingPatches(p,interfaces){
 // Reserve the complete room-to-room wall on a single inward strip before
 // filling the interior. Horizontal/vertical sweeps alone can cut four-way
 // concave-room door walls into several interfaces.
 const unique=values=>values.sort((a,b)=>a-b).filter((v,i,a)=>!i||Math.abs(v-a[i-1])>GEO_EPS);
 const xs=unique([...p.map(v=>v[0]),...interfaces.flatMap(c=>c.vertical?[c.line]:[c.lo,c.hi])]);
 const ys=unique([...p.map(v=>v[1]),...interfaces.flatMap(c=>c.vertical?[c.lo,c.hi]:[c.line])]);
 geoFail((xs.length-1)*(ys.length-1)<=4096,'接口分解超出单元预算。');
 const cells=new Set(),rects=[];
 for(let j=0;j<ys.length-1;j++)for(let i=0;i<xs.length-1;i++)if(inside(p,(xs[i]+xs[i+1])/2,(ys[j]+ys[j+1])/2))cells.add(`${i},${j}`);
 const index=(values,n)=>values.findIndex(v=>Math.abs(v-n)<GEO_EPS);
 for(const c of interfaces){
  const along=c.vertical?ys:xs,normal=c.vertical?xs:ys,n=index(normal,c.line),lo=index(along,c.lo),hi=index(along,c.hi);
  const inward=c.side==='west'||c.side==='north'?n:n-1;
  if(n<0||lo<0||hi<0||inward<0||inward>=normal.length-1)return null;
  const keys=[];for(let a=lo;a<hi;a++)keys.push(c.vertical?`${inward},${a}`:`${a},${inward}`);
  if(keys.some(k=>!cells.has(k)))return null;
  keys.forEach(k=>cells.delete(k));
  rects.push(c.vertical?{x:normal[inward],y:along[lo],w:normal[inward+1]-normal[inward],h:along[hi]-along[lo]}:{x:along[lo],y:normal[inward],w:along[hi]-along[lo],h:normal[inward+1]-normal[inward]});
 }
 for(let j=0;j<ys.length-1;j++)for(let i=0;i<xs.length-1;i++){
  if(!cells.has(`${i},${j}`))continue;
  let end=i+1;while(end<xs.length-1&&cells.has(`${end},${j}`))end++;
  for(let k=i;k<end;k++)cells.delete(`${k},${j}`);
  rects.push({x:xs[i],y:ys[j],w:xs[end]-xs[i],h:ys[j+1]-ys[j]});
 }
 // Merge only exact rectangular unions. This never clips an opening or fills
 // an absent region; protected wall strips can grow but cannot be split.
 let changed=true;
 while(changed){changed=false;outer:for(let i=0;i<rects.length;i++)for(let j=i+1;j<rects.length;j++){
  const a=rects[i],b=rects[j],box=bounds([...roomOutline(a),...roomOutline(b)]);
  if(Math.abs(box.w*box.h-a.w*a.h-b.w*b.h)>GEO_EPS||overlaps(a,b))continue;
  rects.splice(j,1);rects[i]=box;changed=true;break outer;
 }}
 return rects.length<=32?rects:null;
}
export function floorPatches(d){if(isVertical(d))return verticalFloorPatches(d);return d.rooms.flatMap(r=>{
 let rects=[{x:r.x,y:r.y,w:r.w,h:r.h}];
 if(r.outline){
  const horizontal=decompose(r.outline),vertical=decompose(r.outline.map(([x,y])=>[y,x])).map(p=>({x:p.y,y:p.x,w:p.h,h:p.w}));
  const interfaces=d.rooms.filter(b=>b.id!==r.id).flatMap(b=>contactsBetween(r,b));
  // Choose sweep direction from actual interfaces, not a fixture name. This
  // avoids cutting one authored doorway wall into several native assemblies.
  const score=rs=>interfaces.reduce((sum,c)=>sum+rs.filter(p=>roomEdges(p).some(e=>e.side===c.side&&Math.abs(e.line-c.line)<EPS&&Math.min(e.hi,c.hi)-Math.max(e.lo,c.lo)>EPS)).length,0);
  rects=score(vertical)<score(horizontal)?vertical:horizontal;
  if(score(rects)>interfaces.length){
   const protectedPatches=interfacePreservingPatches(r.outline,interfaces);
   if(protectedPatches&&score(protectedPatches)<score(rects))rects=protectedPatches;
  }
 }
 return rects.map((p,i)=>({...p,id:i?`${r.id}-patch-${i}`:r.id,roomId:r.id}));
});}
function polygonConstructionPlan(d){
 const patches=floorPatches(d),map=new Map(patches.map(p=>[p.id,p])),cs=[];
 for(let i=0;i<patches.length;i++)for(let j=i+1;j<patches.length;j++){const c=contact(patches[i],patches[j]);if(c)cs.push(c);}
 const order=[d.startRoomId],parents=new Map();
 for(let i=0;i<order.length;i++)for(const c of cs){const next=c.a===order[i]?c.b:c.b===order[i]?c.a:null;if(next&&!order.includes(next)){parents.set(next,order[i]);order.push(next);}}
 if(order.length!==patches.length)throw Error('分解后的地板存在窄接缝或断开；未允许搭建。');
 const center=r=>[r.x+r.w/2,r.y+r.h/2];
 const parts=order.map((id,i)=>{const r=map.get(id),out={partId:id,relation:'seed',semanticRole:'indoor_space',colorRole:'walkable_floor',size:[r.w,.4,r.h],collisionPolicy:'solid',traversalRole:'support'};if(i){const a=map.get(parents.get(id)),c=contact(a,r),x=center(a),y=center(r);out.anchorPartId=a.id;out.relation={east:'attach_positive_x',west:'attach_negative_x',south:'attach_negative_z',north:'attach_positive_z'}[c.side];out.offset=c.vertical?[0,0,x[1]-y[1]]:[y[0]-x[0],0,0];}return out;});
 const contracts=cs.map((c,i)=>({contractId:`link-${i}`,relation:'walkable_connected',fromPartId:c.a,toPartId:c.b,maxGap:.035,maxHeightDelta:.01,minLateralOverlap:1.25})),placements=[],bindings=[];
 for(const p of d.doors){const g=doorGeometry(d,p),indices=cs.map((c,i)=>({c,i})).filter(({c})=>pair(map.get(c.a).roomId,map.get(c.b).roomId)===pair(p.roomId,p.otherRoomId));
  if(indices.length!==1)throw Error('门所在共享墙被分成多段地板接口；当前适配器不支持，未省略墙体。');
  const{c,i}=indices[0];if(g.lo-.22<c.lo-EPS||g.hi+.22>c.hi+EPS||Math.abs(g.line-c.line)>EPS)throw Error('门洞超出其实际地板接口，未截断开口。');
  const ratio=(g.center-c.lo)/(c.hi-c.lo);placements.push({contractId:contracts[i].contractId,positionRatio:c.vertical?1-ratio:ratio,clearWidth:p.width});bindings.push({doorId:p.id,contractId:contracts[i].contractId});
 }
 // Every inter-room patch interface must have its own wall+portal assembly.
 for(let i=0;i<cs.length;i++)if(map.get(cs[i].a).roomId!==map.get(cs[i].b).roomId&&!bindings.some(b=>b.contractId===contracts[i].contractId))throw Error('未覆盖的房间接口，禁止导出成意外捷径。');
 const frame={schema:'ai.native.room_sketch_coordinate_frame.v1',canvasRight:'+X',canvasDown:'+Y',worldRight:'+X',worldUp:'+Y',canvasDownMapsTo:'-Z',canvasUpMapsTo:'+Z',topViewCamera:'from_-Z_toward_+Z',handedness:'left',worldUnitsPerMeter:1};
 return{schema:'ai.native.construction_plan.v1',planId:'room-sketch-draft',planKind:'level_blockout',themeId:'theme.masonry_fortified.v0.1',briefId:d.id,designIntent:'Developer Boolean room outline. Internal patch seams remain open within one room.',coordinateFrame:frame,origin:[0,.2,0],boundaryMode:'closed',parts,...(contracts.length?{spatialContracts:contracts}:{}),roomPatchBindings:patches.map(p=>({roomId:p.roomId,partId:p.id})),doorContractBindings:bindings,
 topologyContracts:[{contractId:'whole-sketch',relation:'walkable_surface_set_connected',partIds:order,maxGap:.035,maxHeightDelta:.01,minLateralOverlap:1.25}],
 boundaryPrograms:[{programId:'sketch-shell',relation:'synthesize_closed_boundary_from_walkable_union',supportPartIds:order,partIdPrefix:'sketch-wall',semanticRole:'site_enclosure',colorRole:'structural_wall',collisionPolicy:'solid',wallHeight:4,wallThickness:.4,minimumWallHeight:3}],
 ...(placements.length?{buildingAssembly:{boundaryProgramId:'sketch-shell',supportPartIds:order,portalContractIds:placements.map(p=>p.contractId),portalPlacements:placements,roofThickness:.24,postWidth:.22,clearHeight:3.3,clearWidth:1.6}}:{})};
}
export class EditorHistory {
  constructor(d=emptyDocument()){this.doc=clone(d);this.undoStack=[];this.redoStack=[];}
  commit(next,kind){const clean=parseDocument(JSON.stringify(next));this.undoStack.push(clone(this.doc));if(this.undoStack.length>80)this.undoStack.shift();this.redoStack=[];this.setRevision(clean,kind);}
  setRevision(next,kind){
    next.revision=Math.max(this.doc.revision,next.revision)+1;
    const changes=[];
    for(const collection of ['rooms','doors','levels','verticalConnections','floorVoids']){
      const before=new Map((this.doc[collection]??[]).map(x=>[x.id,x])),after=new Map((next[collection]??[]).map(x=>[x.id,x]));
      for(const id of new Set([...before.keys(),...after.keys()]))if(JSON.stringify(before.get(id))!==JSON.stringify(after.get(id)))changes.push({collection,id,before:before.get(id)||null,after:after.get(id)||null});
    }
    const previous=kind==='load_document'?next.history:this.doc.history;
    next.history=[...previous,{revision:next.revision,kind,changes,markers:{before:{startRoomId:this.doc.startRoomId,goalRoomId:this.doc.goalRoomId},after:{startRoomId:next.startRoomId,goalRoomId:next.goalRoomId}}}].slice(-200);this.doc=next;
  }
  undo(){if(!this.undoStack.length)return false;this.redoStack.push(clone(this.doc));this.setRevision(this.undoStack.pop(),'undo');return true;}
  redo(){if(!this.redoStack.length)return false;this.undoStack.push(clone(this.doc));this.setRevision(this.redoStack.pop(),'redo');return true;}
}
