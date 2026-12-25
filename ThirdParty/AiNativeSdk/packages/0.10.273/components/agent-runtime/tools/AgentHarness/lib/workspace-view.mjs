// Read-only presentation models for the native workspace. This module has no
// file, network, provider, tool-execution or scene-mutation access. Coordinates
// are author-owned 2D sketch data for the local UI, never a new model tool.
import {parseMapFile} from '../../RoomSketch/files.mjs';
import {roomOutline,doorGeometry,bounds,area} from '../../RoomSketch/model.mjs';

export const WORKSPACE_VIEW_LIMITS=Object.freeze({
  mapCharacters:2_000_000,conversationEntries:200,entryCharacters:12_000,
  conversationCharacters:120_000,
});
const plain=value=>value!==null&&typeof value==='object'&&!Array.isArray(value);
const own=(value,key)=>Object.hasOwn(value,key);

// Strip terminal escape/control characters, not HTML: consumers must bind the
// result as text (e.g. WPF TextBlock.Text), never parse it as markup or actions.
function displayText(value,limit){
  let text=value.replace(/\u001b\][^\u0007\u001b]*(?:\u0007|\u001b\\)/g,'')
    .replace(/(?:\u001b\[|\u009b)[0-?]*[ -/]*[@-~]/g,'')
    .replace(/\u001b[ -/]*[@-~]/g,'')
    .replace(/[\u0000-\u0008\u000b\u000c\u000e-\u001f\u007f-\u009f]/g,'')
    .replace(/\bBearer[ \t]+[A-Za-z0-9._~+\/-]+=*/gi,'Bearer [redacted]')
    .replace(/\bsk-[A-Za-z0-9_-]+/g,'[redacted]');
  const truncated=text.length>limit;
  text=text.slice(0,limit);
  // A UTF-16 budget must not emit half of a supplementary Unicode character.
  if(/[\ud800-\udbff]$/.test(text))text=text.slice(0,-1);
  return {text,truncated};
}
const label=(value,limit)=>displayText(value,limit).text;

/** Explicit visible transcript only; never inspect replay or private content.
 * Entries are trusted caller-created {role:'user'|'assistant',text:string}
 * wrappers. Other fields, roles, inherited fields and nested content are not
 * projection sources. The returned text carries no UI-command authority.
 */
export function projectConversation(entries){
  if(!Array.isArray(entries))throw Error('workspace_conversation_entries_invalid');
  if(entries.length>WORKSPACE_VIEW_LIMITS.conversationEntries)
    throw Error('workspace_conversation_entry_budget_exceeded');
  const messages=[];let remaining=WORKSPACE_VIEW_LIMITS.conversationCharacters;
  for(const entry of entries){
    if(!plain(entry)||!own(entry,'role')||!['user','assistant'].includes(entry.role)||
      !own(entry,'text')||typeof entry.text!=='string')continue;
    if(remaining===0)break;
    const projected=displayText(entry.text,Math.min(remaining,WORKSPACE_VIEW_LIMITS.entryCharacters));
    remaining-=projected.text.length;
    messages.push({role:entry.role,...projected});
  }
  return messages;
}

/** A local UI thumbnail, recomputed from the authoritative saved sketch.
 * parseMapFile owns source validation, including its 24-room / 48-door limits.
 * Bundle graph/construction/preview snapshots and arbitrary extra fields never
 * become UI facts. A successful projection proves neither build nor playability.
 */
export function describeWorkspaceSketch(document){
  if(!plain(document))throw Error('workspace_sketch_document_invalid');
  const serialized=JSON.stringify(document);
  if(serialized.length>WORKSPACE_VIEW_LIMITS.mapCharacters)
    throw Error('workspace_sketch_character_budget_exceeded');
  const source=parseMapFile(serialized);
  const rooms=source.rooms.map(room=>{
    const outline=roomOutline(room).map(point=>[...point]);
    const settings=room.furnishing?.lighting;
    return {roomId:room.id,name:label(room.name,60),purpose:label(room.purpose,200),
      outline,bounds:bounds(outline),grossAreaM2:area(outline),
      start:source.startRoomId===room.id,goal:source.goalRoomId===room.id,
      ...(room.levelId?{levelId:room.levelId}:{}),
      geometrySummary:{outlineKind:room.outline?'orthogonal_polygon':'rectangle',
        outlineVertexCount:outline.length,partitionCount:(room.partition?1:0)+(room.partitions?.length??0),
        environment:room.environment??'indoor'},
      lighting:{source:settings?'author_selection':'theme_default',tone:settings?.tone??'theme',
        intensityScale:settings?.intensityScale??1,
        shadowPreference:room.furnishing?.shadowPreference??'auto',
        targetPartId:settings?.targetPartId?label(settings.targetPartId,160):null}};
  });
  const doors=source.doors.map(door=>{
    const geometry=doorGeometry(source,door);
    return {doorId:door.id,roomId:door.roomId,otherRoomId:door.otherRoomId,side:door.side,
      widthMeters:door.width,center:[geometry.x,geometry.y],
      start:geometry.vertical?[geometry.line,geometry.lo]:[geometry.lo,geometry.line],
      end:geometry.vertical?[geometry.line,geometry.hi]:[geometry.hi,geometry.line],
      ...(source.rooms.find(room=>room.id===door.roomId).levelId?
        {levelId:source.rooms.find(room=>room.id===door.roomId).levelId}:{})};
  });
  const points=[...rooms.flatMap(room=>room.outline),...doors.flatMap(door=>[door.start,door.end])];
  return {schema:'ai.native.workspace_sketch.v1',status:'authoring_preview_only',
    readOnly:true,localUiOnly:true,textIsUntrustedData:true,
    mapId:source.id,title:label(source.title,60),revision:source.revision,units:source.units,
    coordinateConvention:'sketch_x_right_y_down',bounds:points.length?bounds(points):null,
    rooms,doors,startRoomId:source.startRoomId,goalRoomId:source.goalRoomId,
    levels:(source.levels??[]).map(level=>({levelId:level.id,name:label(level.name,40),
      elevationMeters:level.elevationMeters})),
    verticalConnectionCount:source.verticalConnections?.length??0,
    designGenerated:false,runtimeVerified:false,actorPlaytestAuthorized:false,
    productionSceneModified:false};
}
