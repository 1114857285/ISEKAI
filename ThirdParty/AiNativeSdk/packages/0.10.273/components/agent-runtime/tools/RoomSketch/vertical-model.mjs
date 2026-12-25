// Authoring v0.5. No Runtime authority. The saved source is never flattened.
import {parseDocument,clone,roomOutline,decompose,inspect,interpretSketch,overlappingDoorGroups,unionRoomOutlines,bounds,area} from './model.mjs';
import {sizeStraightFlight} from '../RoomVerticalDesign/stair-flight.mjs';
export const VERTICAL_SCHEMA='ai.native.room_sketch.v0.5';
export const SITE_SCHEMA='ai.native.room_sketch.v0.6';
export const ZONED_SITE_SCHEMA='ai.native.room_sketch.v0.7';
// Only an explicitly labelled canvas estimate. Import must use project calibration.
export const PREVIEW_CALIBRATION={coordinateSystem:{worldUnitsPerMeter:1},player:{capsuleRadiusMeters:.34,capsuleHeightMeters:1.8,skinWidthMeters:.035,stepHeightMeters:.38,maximumWalkableSlopeDegrees:50},camera:{collisionRadiusMeters:.25}};
const fail=(ok,text)=>{if(!ok)throw Error(text);},finite=Number.isFinite,EPS=1e-6;
const id=(v,p)=>typeof v==='string'&&new RegExp(`^${p}-[a-z0-9-]{1,48}$`).test(v);
export const isVertical=d=>[VERTICAL_SCHEMA,SITE_SCHEMA,ZONED_SITE_SCHEMA].includes(d.schema);
export function setSiteLayout(d,roomId,layout){
 fail(['','approach','arrival_court'].includes(layout),'未知的场地配方。');
 const next=clone(d),room=next.rooms.find(r=>r.id===roomId);
 fail(room?.environment==='outdoor','场地配方只能用于露天空间。');
 next.schema=ZONED_SITE_SCHEMA;if(layout)room.siteLayout=layout;else delete room.siteLayout;
 return parseVertical(next);
}
export function setRoomEnvironment(d,roomId,environment){
 fail(['indoor','outdoor'].includes(environment),'未知的室内外类型。');
 const next=upgradeLevels(d);if(next.schema!==ZONED_SITE_SCHEMA)next.schema=SITE_SCHEMA;
 fail(next.rooms.some(r=>r.id===roomId),'空间不存在。');
 next.rooms.forEach(r=>r.environment=r.id===roomId?environment:(r.environment??'indoor'));
 fail(!next.rooms.some(r=>r.environment!=='outdoor'&&r.siteLayout),'请先清除场地配方，再改为室内。');
 return parseVertical(next);
}
export const documentLevels=d=>isVertical(d)?d.levels:[{id:'l-ground',name:'一层',elevationMeters:0}];
export const roomLevel=(d,r)=>isVertical(d)?r.levelId:'l-ground';
// Ports follow a room translation, not a resize. Old opening consent stays stale.
export function translateStairPorts(connections,roomId,dx,dy){
 return connections.map(c=>({...clone(c),...Object.fromEntries(['from','to'].map(key=>[key,c[key].roomId===roomId?{...c[key],point:[c[key].point[0]+dx,c[key].point[1]+dy]}:clone(c[key])]))}));
}
export function upgradeLevels(d){
 const next=clone(d);if(isVertical(next))return next;
 next.schema=VERTICAL_SCHEMA;next.levels=documentLevels(d);next.rooms.forEach(r=>r.levelId='l-ground');
 next.verticalConnections=[];next.floorVoids=[];return next;
}
// A structure copy is a proposal, not an instruction to copy gameplay or prior
// validation. New objects receive new identities; source geometry is untouched.
export function proposeUpperLevel(d,{sourceLevelId,roomIds=null,mode='shell',name,elevationMeters}={}){
 parseDocument(JSON.stringify(d));
 const proposed=upgradeLevels(d),source=proposed.levels.find(l=>l.id===sourceLevelId);
 fail(source,'请选择作为基础的楼层。');fail(proposed.levels.length<8,'当前最多 8 层。');
 fail(['shell','layout'].includes(mode),'未知的结构继承方式。');
 const all=proposed.rooms.filter(r=>r.levelId===sourceLevelId);
 fail(roomIds===null||(Array.isArray(roomIds)&&roomIds.length>0&&new Set(roomIds).size===roomIds.length&&roomIds.every(id=>all.some(r=>r.id===id))),'所选空间必须存在且都在基础楼层。');
 const rooms=all.filter(r=>(roomIds===null||roomIds.includes(r.id))&&(roomIds!==null||r.environment!=='outdoor'));fail(rooms.length,'没有可继承的室内空间；露天场地不自动复制为上层。');
 fail(rooms.every(r=>r.environment!=='outdoor'),'露天空间不能直接继承为上层建筑；请仅选择室内空间。');
 const top=Math.max(...proposed.levels.map(l=>l.elevationMeters));
 const lower=proposed.levels.filter(l=>l.elevationMeters<source.elevationMeters).sort((a,b)=>b.elevationMeters-a.elevationMeters)[0];
 const rise=lower?source.elevationMeters-lower.elevationMeters:3.2;
 const elevation=elevationMeters??Math.round((top+rise)*1000)/1000;
 fail(finite(elevation)&&elevation>top,'新增上层必须高于现有最高层；不会挤入或移动原有楼层。');
 const used=new Set([...proposed.levels,...proposed.rooms,...proposed.doors,...proposed.rooms.flatMap(r=>[...(r.partitions??[]),...(r.partition?[r.partition]:[])])].map(x=>x.id));
 const fresh=prefix=>{let n=1;while(used.has(`${prefix}-${n}`))n++;const id=`${prefix}-${n}`;used.add(id);return id;};
 const level={id:fresh('l-inherited'),name:name??`${proposed.levels.length+1}层`,elevationMeters:elevation};
 const copied=[],roomMap={},doorMap={},sourceIds=new Set(rooms.map(r=>r.id));
 if(mode==='layout')for(const r of rooms){
  const next={id:fresh('r-inherited'),name:`上层空间 ${copied.length+1}`,purpose:'',x:r.x,y:r.y,w:r.w,h:r.h,levelId:level.id};
  if(r.outline)next.outline=clone(r.outline);
  if(r.partition)next.partition={...clone(r.partition),id:fresh('wall-inherited')};
  if(r.partitions)next.partitions=r.partitions.map(w=>({...clone(w),id:fresh('wall-inherited')}));
  roomMap[r.id]=next.id;copied.push(next);
 }else{
  let outlines;try{outlines=unionRoomOutlines(rooms);}catch(e){throw Error(`${e.message} 可改用“保留房间分隔”，不会填平原来的空洞。`);}
  for(const outline of outlines)copied.push({id:fresh('r-inherited'),name:`上层空间 ${copied.length+1}`,purpose:'',...bounds(outline),outline,levelId:level.id});
 }
 const sourceDoors=proposed.doors.filter(p=>sourceIds.has(p.roomId)||sourceIds.has(p.otherRoomId)),copiedDoors=[];
 if(mode==='layout')for(const p of sourceDoors)if(sourceIds.has(p.roomId)&&sourceIds.has(p.otherRoomId)){
  const door={id:fresh('d-inherited'),roomId:roomMap[p.roomId],otherRoomId:roomMap[p.otherRoomId],side:p.side,at:p.at,width:p.width};
  if(p.edgeIndex!==undefined)door.edgeIndex=p.edgeIndex;
  doorMap[p.id]=door.id;copiedDoors.push(door);
 }
 if([SITE_SCHEMA,ZONED_SITE_SCHEMA].includes(proposed.schema))copied.forEach(r=>r.environment='indoor');
 proposed.levels.push(level);proposed.rooms.push(...copied);proposed.doors.push(...copiedDoors);
 parseVertical(proposed);
 return {sourceRevision:d.revision,sourceKey:JSON.stringify(d),sourceLevelId,sourceRoomIds:rooms.map(r=>r.id),levelId:level.id,mode,proposed,roomMap,doorMap,
  summary:{sourceName:source.name,levelName:level.name,elevationMeters:elevation,roomCount:copied.length,doorCount:copiedDoors.length,
   wallCount:copied.reduce((n,r)=>n+(r.partitions?.length??0)+(r.partition?1:0),0),areaSquareMeters:copied.reduce((n,r)=>n+area(roomOutline(r)),0),
   omittedDoorCount:sourceDoors.length-copiedDoors.length,sourceNames:rooms.map(r=>r.name)},
  runtimeVerified:false,actorPlaytestAuthorized:false};
}
export function acceptUpperLevel(d,proposal){
 fail(proposal&&proposal.sourceKey===JSON.stringify(d),'原图已变化，请重新预览上层结构。');
 return parseVertical(proposal.proposed);
}
export function parseVertical(d){
 fail(d.rooms?.every(r=>[SITE_SCHEMA,ZONED_SITE_SCHEMA].includes(d.schema)?['indoor','outdoor'].includes(r.environment):r.environment===undefined),'室内外类型需要 v0.6 且每个空间必须明确标注；旧图不能静默忽略。');
 fail(d.rooms?.every(r=>r.siteLayout===undefined||(d.schema===ZONED_SITE_SCHEMA&&r.environment==='outdoor'&&['approach','arrival_court'].includes(r.siteLayout))),'场地配方需要 v0.7 和露天空间；不能静默忽略。');
 fail(Array.isArray(d.levels)&&d.levels.length>0&&d.levels.length<=8,'楼层需要 1–8 层。');
 const levels=new Set(),heights=new Set();
 for(const l of d.levels){fail(id(l.id,'l')&&!levels.has(l.id)&&typeof l.name==='string'&&l.name.trim()&&l.name.length<=40&&finite(l.elevationMeters)&&Math.abs(l.elevationMeters)<=30,'楼层 ID、名称或标高无效。');
  fail(!heights.has(l.elevationMeters),'不同楼层不能使用同一个标高；请合并到同一层编辑。');levels.add(l.id);heights.add(l.elevationMeters);}
 fail(Array.isArray(d.rooms)&&d.rooms.every(r=>levels.has(r.levelId)),'房间必须绑定存在的楼层。');
 const flat=clone(d);flat.schema='ai.native.room_sketch.v0.4';delete flat.levels;delete flat.verticalConnections;delete flat.floorVoids;
 flat.rooms.forEach(r=>{delete r.levelId;delete r.environment;delete r.siteLayout;});
 parseDocument(JSON.stringify(flat));
 const rooms=new Map(d.rooms.map(r=>[r.id,r]));
 for(const p of d.doors)if(p.otherRoomId)fail(rooms.get(p.roomId).levelId===rooms.get(p.otherRoomId).levelId,'普通房门不能跨层；请使用楼梯连接。');
 fail(Array.isArray(d.verticalConnections)&&d.verticalConnections.length<=8&&Array.isArray(d.floorVoids)&&d.floorVoids.length<=8,'楼梯或开洞数据无效（当前最多 8 处）。');
 const connections=new Set();
 for(const c of d.verticalConnections){
  fail(id(c.id,'stair')&&!connections.has(c.id)&&c.kind==='straight_stair','楼梯 ID 重复或类型不支持。');connections.add(c.id);
  for(const p of [c.from,c.to])fail(p&&rooms.has(p.roomId)&&Array.isArray(p.point)&&p.point.length===2&&p.point.every(n=>finite(n)&&Math.abs(n)<=250),'楼梯连接口无效。');
  fail(c.from.roomId!==c.to.roomId&&rooms.get(c.from.roomId).levelId!==rooms.get(c.to.roomId).levelId,'楼梯需要连接不同楼层的两个空间。');
  fail(finite(c.clearWidthMeters)&&c.clearWidthMeters>=.1&&c.clearWidthMeters<=8&&finite(c.landingDepthMeters)&&c.landingDepthMeters>=.1&&c.landingDepthMeters<=8,'楼梯宽度/平台尺寸无效。');
 }
 const voids=new Set();
 for(const v of d.floorVoids){fail(id(v.id,'void')&&!voids.has(v.id)&&connections.has(v.connectionId)&&rooms.has(v.roomId)&&typeof v.geometryKey==='string'&&v.geometryKey.length<20000,'开洞绑定无效。');voids.add(v.id);
  fail(v.rect&&['x','y','w','h'].every(k=>finite(v.rect[k]))&&v.rect.w>0&&v.rect.h>0,'开洞范围无效。');}
 fail(new Set(d.floorVoids.map(v=>v.connectionId)).size===d.floorVoids.length,'同一楼梯不能有重复开洞记录。');
 return clone(d);
}
export function levelDocument(d,levelId){
 const rooms=d.rooms.filter(r=>r.levelId===levelId),ids=new Set(rooms.map(r=>r.id));
 return {...clone(d),schema:'ai.native.room_sketch.v0.4',levels:undefined,verticalConnections:undefined,floorVoids:undefined,
  rooms:clone(rooms).map(r=>{delete r.environment;delete r.siteLayout;return r;}),doors:clone(d.doors.filter(p=>ids.has(p.roomId))),startRoomId:ids.has(d.startRoomId)?d.startRoomId:rooms[0]?.id??null,goalRoomId:ids.has(d.goalRoomId)?d.goalRoomId:null};
}
const overlapArea=(a,b)=>Math.max(0,Math.min(a.x+a.w,b.x+b.w)-Math.max(a.x,b.x))*Math.max(0,Math.min(a.y+a.h,b.y+b.h)-Math.max(a.y,b.y));
const covered=(r,rect)=>Math.abs(decompose(roomOutline(r)).reduce((n,p)=>n+overlapArea(p,rect),0)-rect.w*rect.h)<EPS;
function corridor(a,b,width){return Math.abs(a[0]-b[0])<EPS?{x:a[0]-width/2,y:Math.min(a[1],b[1]),w:width,h:Math.abs(b[1]-a[1])}:{x:Math.min(a[0],b[0]),y:a[1]-width/2,w:Math.abs(b[0]-a[0]),h:width};}
export function stairLayout(d,c,calibration=PREVIEW_CALIBRATION){
 const from=d.rooms.find(r=>r.id===c.from.roomId),to=d.rooms.find(r=>r.id===c.to.roomId);
 fail(from&&to,'楼梯连接的房间已不存在。');
 const lower=d.levels.find(l=>l.id===from.levelId),upper=d.levels.find(l=>l.id===to.levelId);
 fail(lower&&upper&&upper.elevationMeters>lower.elevationMeters,'请从低层连接到高层；上下行测试仍须双向进行。');
 const a=c.from.point,b=c.to.point,dx=b[0]-a[0],dy=b[1]-a[1],length=Math.hypot(dx,dy);
 fail((Math.abs(dx)<EPS)!==(Math.abs(dy)<EPS),'首版直楼梯需要沿画布横向或纵向连接，未自动移动端口。');
 const sizing=sizeStraightFlight({riseMeters:upper.elevationMeters-lower.elevationMeters,runMeters:length-c.landingDepthMeters,
  clearWidthMeters:c.clearWidthMeters,landingDepthMeters:c.landingDepthMeters},calibration);
 const direction=[dx/length,dy/length],at=t=>[a[0]+direction[0]*t,a[1]+direction[1]*t],half=c.landingDepthMeters/2;
 const lowerLanding=corridor(at(-half),at(half),c.clearWidthMeters),upperLanding=corridor(at(length-half),at(length+half),c.clearWidthMeters);
 fail(covered(from,lowerLanding)&&covered(to,upperLanding),'上下端口的落脚平台超出房间；请移动连接点或扩大空间。');
 const flight=corridor(at(half),at(length-half),c.clearWidthMeters);
 const opening=corridor(at(half+sizing.requiredUpperSlabOpening.fromAlongFlightMeters),at(length-half),c.clearWidthMeters);
 const openingArea=decompose(roomOutline(to)).reduce((n,p)=>n+overlapArea(p,opening),0);
 const geometryKey=JSON.stringify({connection:c,fromOutline:roomOutline(from),toOutline:roomOutline(to),lowerHeight:lower.elevationMeters,upperHeight:upper.elevationMeters,opening,requiredHeadroom:sizing.requiredHeadroomMeters,standingDiameter:sizing.standingDiameterMeters});
 const saved=d.floorVoids.find(v=>v.connectionId===c.id),accepted=!!saved&&saved.roomId===to.id&&saved.geometryKey===geometryKey&&JSON.stringify(saved.rect)===JSON.stringify(opening);
 return {connectionId:c.id,fromRoomId:from.id,toRoomId:to.id,fromLevelId:lower.id,toLevelId:upper.id,lowerLanding,upperLanding,flight,
  opening,openingAreaSquareMeters:openingArea,openingRequired:openingArea>EPS,openingAccepted:accepted,geometryKey,sizing,
  calibrationSource:calibration===PREVIEW_CALIBRATION?'canvas_estimate_not_project_calibration':'project_calibration',runtimeVerified:false};
}
export function acceptStairOpening(d,connectionId){
 const next=clone(d),c=next.verticalConnections.find(c=>c.id===connectionId);fail(c,'请先选择楼梯。');const v=stairLayout(next,c);
 fail(v.openingRequired,'楼梯没有穿过此目标房间的楼板，不需要开洞。');
 next.floorVoids=next.floorVoids.filter(x=>x.connectionId!==connectionId);
 next.floorVoids.push({id:'void-'+connectionId.slice(6),connectionId,roomId:v.toRoomId,rect:v.opening,geometryKey:v.geometryKey});return parseVertical(next);
}
export function subtractFloorRect(p,hole){
 const x0=Math.max(p.x,hole.x),x1=Math.min(p.x+p.w,hole.x+hole.w),y0=Math.max(p.y,hole.y),y1=Math.min(p.y+p.h,hole.y+hole.h);
 if(x1-x0<=EPS||y1-y0<=EPS)return [p];
 return [{x:p.x,y:p.y,w:p.w,h:y0-p.y},{x:p.x,y:y1,w:p.w,h:p.y+p.h-y1},
  {x:p.x,y:y0,w:x0-p.x,h:y1-y0},{x:x1,y:y0,w:p.x+p.w-x1,h:y1-y0}].filter(r=>r.w>EPS&&r.h>EPS);
}
export function verticalFloorPatches(d,calibration=PREVIEW_CALIBRATION){
 const layouts=d.verticalConnections.map(c=>{try{return stairLayout(d,c,calibration);}catch{return null;}});
 return d.rooms.flatMap(r=>{
  let patches=decompose(roomOutline(r));
  for(const v of layouts.filter(v=>v?.openingAccepted&&v.toRoomId===r.id))patches=patches.flatMap(p=>subtractFloorRect(p,v.opening));
  fail(patches.length<=64,'开洞后的地板分片超出作者预览预算，未截断。');
  return patches.map((p,i)=>({...p,id:i?`${r.id}-patch-${i}`:r.id,roomId:r.id,levelId:r.levelId,elevationMeters:d.levels.find(l=>l.id===r.levelId).elevationMeters}));
 });
}
export function interpretVertical(d){
 const proposed=clone(d),changes=[],issues=[];let safe=true;
 for(const l of d.levels){const r=interpretSketch(levelDocument(d,l.id));safe&&=!r.issues.length;
  changes.push(...r.changes);issues.push(...r.issues);
  for(const collection of ['rooms','doors'])for(const value of r.proposed[collection]){const i=proposed[collection].findIndex(x=>x.id===value.id);
   if(collection==='rooms'){const before=proposed.rooms[i];if(before.environment)value.environment=before.environment;if(before.siteLayout)value.siteLayout=before.siteLayout;proposed.verticalConnections=translateStairPorts(proposed.verticalConnections,value.id,value.x-before.x,value.y-before.y);}
   proposed[collection][i]=value;}}
 return {policyId:'same_level_only_v0.5',sourceRevision:d.revision,proposed,changes,issues,canApply:safe&&changes.length>0,requiresAcceptance:changes.length>0};
}
export function inspectVertical(d,{requireGoal=false}={}){
 const findings=[],contacts=[],validDoors=[];
 for(const l of d.levels){const flat=levelDocument(d,l.id);if(!flat.rooms.length)continue;const v=inspect(flat);
  findings.push(...v.findings.filter(f=>!['rooms_disconnected','start_required','sealed_adjacency_unsupported','multiple_interfaces_unsupported'].includes(f.code)));contacts.push(...v.contacts);validDoors.push(...v.validDoors);}
 const add=(code,text,ids=[])=>findings.push({code,text,ids,kind:'error'}),links=validDoors.map(p=>[p.roomId,p.otherRoomId]);
 if(!d.rooms.length)add('no_rooms','先在当前楼层画房间。');
 if(!d.startRoomId)add('start_required','请选择起点房间。');
 if(requireGoal&&!d.goalRoomId)add('goal_required','路线测试前请选择目标。');
 for(const c of d.verticalConnections)try{const v=stairLayout(d,c);links.push([c.from.roomId,c.to.roomId]);
  if(v.openingRequired&&!v.openingAccepted)findings.push({code:'floor_void_consent_required',kind:'question',ids:[c.id],text:'楼梯需要上层楼板让位。请检查橙色范围并接受开洞；未自动切除。'});
 }catch(e){add('vertical_connection_invalid',e.message,[c.id]);}
 const reached=new Set(d.rooms.length?[d.rooms[0].id]:[]);
 for(let n=0;n<d.rooms.length;n++)for(const[a,b]of links){if(reached.has(a))reached.add(b);if(reached.has(b))reached.add(a);}
 if(reached.size!==d.rooms.length)add('rooms_disconnected','仍有空间未通过房门或楼梯连接；不同楼层的投影重叠不等于连通。',d.rooms.filter(r=>!reached.has(r.id)).map(r=>r.id));
 return {findings,contacts,validDoors,eligible:!findings.length};
}
export function assessVertical(d){
 const interpretation=interpretVertical(d),checks=inspectVertical(interpretation.canApply?interpretation.proposed:d);
 const findings=[...interpretation.issues,...checks.findings];
 if(interpretation.canApply)findings.unshift({code:'alignment_proposed',kind:'proposal',ids:interpretation.changes.map(c=>c.id),text:'当前建议只整理同层房间，不移动其他楼层；楼梯开洞可能需要重新确认。'});
 const duplicateDoorGroups=overlappingDoorGroups(d);
 if(duplicateDoorGroups.length)findings.push({code:'overlapping_doors_need_confirmation',kind:'question',ids:duplicateDoorGroups.flatMap(g=>g.doorIds),text:'同层存在重叠门标记，请确认合并。'});
 return {...checks,findings,interpretation,duplicateDoorGroups,eligible:!findings.length};
}
export function prepareVerticalStructure(d,calibration=PREVIEW_CALIBRATION){
 parseVertical(d);const layouts=d.verticalConnections.map(c=>stairLayout(d,c,calibration));
 return {status:'authoring_structure_only',levels:clone(d.levels),connections:layouts,floorPatches:verticalFloorPatches(d,calibration),
  runtimeLoweringStatus:'vertical_runtime_lowering_pending',runtimeVerified:false,actorPlaytestAuthorized:false};
}
