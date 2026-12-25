// File names are presentation metadata; never replace document/room IDs.
import {parseDocument,clone,designGraph,constructionPlan,roomOutline,area} from './model.mjs';
import {isVertical} from './vertical-model.mjs';
import {purposeOutcome} from './purpose-outcome.mjs';

export function cleanMapName(value){
 const name=String(value??'').trim().replace(/\.json$/i,'').replace(/[<>:"/\\|?*\u0000-\u001f\u007f]/g,'_').replace(/[. ]+$/g,'').slice(0,60).replace(/[. ]+$/g,'');
 if(!name)return '未命名地图';
 return /^(con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$)/i.test(name)?`地图-${name}`:name;
}
export function mapFileName(name){return cleanMapName(name)+'.json';}
export function mapTitle(d,fileName=''){
 return cleanMapName(typeof d.title==='string'&&d.title.trim()?d.title:fileName||'未命名地图');
}
export function parseMapFile(text,fileName=''){
 const data=JSON.parse(text.replace(/^\uFEFF/,''));
 const d=parseDocument(JSON.stringify(data?.schema==='ai.native.room_sketch_bundle.v0.1'?data.sketch:data));
 d.title=mapTitle(d,fileName.replace(/-技术数据\.json$/i,'.json'));
 return d;
}
// Authoring-only handoff. Never infer a style from keywords or reinterpret a door.
// Kept in the existing shared file module so saving needs no new browser service.
export function roomThemeRequest(document){
 const d=parseDocument(JSON.stringify(document));
 const rooms=d.rooms.map(r=>{
  const promptUnits=[{id:`${r.id}/purpose`,text:r.purpose}];
  for(const w of r.partitions??[])if(w.description?.trim())promptUnits.push({id:`${r.id}/partition/${w.id}`,text:w.description,sourcePartitionId:w.id});
  for(const [i,s]of (Array.isArray(r.booleanSources)?r.booleanSources:[]).entries())
   if(typeof s?.purpose==='string'&&s.purpose.trim()&&s.purpose!==r.purpose)
    promptUnits.push({id:`${r.id}/merged/${i}`,text:s.purpose,sourceRoomId:s.id,sourceRoomName:s.name});
  return {roomId:r.id,name:r.name,...(isVertical(d)?{levelId:r.levelId}:{}),...(r.environment?{environment:r.environment}:{}),...(r.siteLayout?{siteLayout:r.siteLayout}:{}),promptUnits,outline:clone(roomOutline(r)),
   grossAreaM2:area(roomOutline(r)),partition:clone(r.partition??null),partitions:clone(r.partitions??[]),...(r.furnishing?{furnishing:clone(r.furnishing)}:{}),
   doorIds:d.doors.filter(p=>p.roomId===r.id||p.otherRoomId===r.id).map(p=>p.id)};
 });
 return {schema:isVertical(d)?'ai.native.room_theme_request.v0.2':'ai.native.room_theme_request.v0.1',status:'authoring_input_only',
  source:{mapId:d.id,units:d.units,coordinateConvention:'sketch_x_right_y_down_to_world_x_right_z_negative',
   rooms,doors:clone(d.doors),...(isVertical(d)?{levels:clone(d.levels),verticalConnections:clone(d.verticalConnections),floorVoids:clone(d.floorVoids)}:{}),startRoomId:d.startRoomId,goalRoomId:d.goalRoomId},
  roomsWithPrompt:rooms.filter(r=>r.promptUnits.some(p=>p.text.trim())).length,
  missingPromptRoomIds:rooms.filter(r=>!r.promptUnits.some(p=>p.text.trim())).map(r=>r.roomId),
  activityIntent:purposeOutcome(d),areaMeaning:'gross_outline_not_usable_area',derivedDataPolicy:'recompute_from_sketch_on_import',
  designGenerated:false,runtimeVerified:false,actorPlaytestAuthorized:false};
}
// One user file: source remains authoritative; the graph/plan are only a
// convenient snapshot for diagnostics and must be recomputed on import.
export function createMapFile(d,activityPreview=null,interiorPreview=null){
 const graph=designGraph(d);
 let plan=null;
 if(!isVertical(d)&&!graph.findings.length&&!d.rooms.some(r=>r.partition||r.partitions?.length))try{plan=constructionPlan(d);}catch(e){graph.findings.push({code:'construction_lowering_unsupported',kind:'unsupported',ids:[],text:e.message});graph.status='authoring_blocked';}
 if(d.rooms.some(r=>r.partition||r.partitions?.length))graph.constructionCalibrationStatus='resolved_from_project_on_import';
 return {schema:'ai.native.room_sketch_bundle.v0.1',sketch:clone(d),graph,constructionPlan:plan,roomThemeRequest:roomThemeRequest(d),...(activityPreview?{activityPreview:clone(activityPreview)}:{}),...(interiorPreview?{interiorPreview:clone(interiorPreview)}:{}),derivedDataPolicy:'recompute_from_sketch_on_import',runtimeVerified:false,actorPlaytestAuthorized:false};
}
