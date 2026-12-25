// Frontend-neutral author approval contract. The Agent and editor share this
// validator; reasons are untrusted design data, never executable instructions.
import {parseMapFile} from './files.mjs';
import {INTERIOR_RECIPES,validateInteriorSelection,interiorStructureSupportReasons} from './interior-recipes.mjs';
import {validateActivityGroups,activityGroupsEquivalent} from './activity-groups.mjs';

const plain=value=>value!==null&&typeof value==='object'&&!Array.isArray(value);
const check=(value,code)=>{if(!value)throw Error(code);};
const clean=document=>parseMapFile(JSON.stringify(document));
const selectionKeys=['roomId','recipeId','entryDoorId','circulation','activityGroups','rationale','unresolvedRequirements'];
const requiredKeys=['roomId','recipeId','rationale','unresolvedRequirements'];
const proposalKeys=['schema','id','baseDigest','mapId','baseRevision','rooms','status','runtimeVerified','actorPlaytestAuthorized','productionSceneModified'];
const boundary=Object.freeze({runtimeVerified:false,actorPlaytestAuthorized:false,productionSceneModified:false});

function canonical(value){
 if(Array.isArray(value))return '['+value.map(canonical).join(',')+']';
 if(plain(value))return '{'+Object.keys(value).sort().map(key=>JSON.stringify(key)+':'+canonical(value[key])).join(',')+'}';
 return JSON.stringify(value);
}
export async function roomDesignDocumentDigest(document){
 const bytes=new TextEncoder().encode(canonical(clean(document)));
 check(globalThis.crypto?.subtle,'room_design_proposal_digest_unavailable');
 const digest=await globalThis.crypto.subtle.digest('SHA-256',bytes);
 return Array.from(new Uint8Array(digest),byte=>byte.toString(16).padStart(2,'0')).join('');
}

// Pure selection lowering. No coordinates, paths, shell commands, prompt
// rewrites, lighting edits or author-owned choice replacement are accepted.
export function applyRoomDesignSelections(document,selections){
 const source=clean(document);
 check(Array.isArray(selections)&&selections.length>0&&selections.length<=Math.min(24,source.rooms.length),
  'map_room_selections_budget_invalid');
 const seen=new Set();
 for(const selection of selections){
  check(plain(selection)&&Object.keys(selection).every(key=>selectionKeys.includes(key))&&
   requiredKeys.every(key=>Object.hasOwn(selection,key)),'map_room_selection_arguments_invalid');
  const room=source.rooms.find(item=>item.id===selection.roomId);
  check(room,'map_room_selection_room_unknown');
  check(!seen.has(room.id),'map_room_selection_room_duplicate');seen.add(room.id);
  check(INTERIOR_RECIPES.some(item=>item.id===selection.recipeId),'map_room_selection_recipe_unknown');
  check(typeof selection.rationale==='string'&&selection.rationale.trim().length>0&&selection.rationale.length<=1200,
   'map_room_selection_rationale_invalid');
  check(Array.isArray(selection.unresolvedRequirements)&&selection.unresolvedRequirements.length<=24&&
   selection.unresolvedRequirements.every(item=>typeof item==='string'&&item.trim().length>0&&item.length<=500),
   'map_room_selection_unresolved_invalid');
  if(Object.hasOwn(selection,'entryDoorId'))check(typeof selection.entryDoorId==='string'&&source.doors.some(door=>
   door.id===selection.entryDoorId&&(door.roomId===room.id||door.otherRoomId===room.id)),
   'map_room_selection_entry_not_authored');
  if(Object.hasOwn(selection,'circulation'))check(['direct','furniture_detour'].includes(selection.circulation),
   'map_room_selection_circulation_invalid');
  const existing=room.furnishing;
  check(!existing||existing.recipeId===selection.recipeId,'map_room_selection_author_recipe_conflict');
  for(const key of ['entryDoorId','circulation'])check(!existing||!Object.hasOwn(existing,key)||
   !Object.hasOwn(selection,key)||existing[key]===selection[key],'map_room_selection_author_'+key+'_conflict');
  if(Object.hasOwn(selection,'activityGroups')){
   validateActivityGroups(selection.activityGroups,{subject:INTERIOR_RECIPES.find(item=>item.id===selection.recipeId).subject,
    circulation:selection.circulation??existing?.circulation??'direct'});
   check(!existing||!Object.hasOwn(existing,'activityGroups')||activityGroupsEquivalent(existing.activityGroups,selection.activityGroups),
    'map_room_selection_author_activityGroups_conflict');
  }
  const reasons=interiorStructureSupportReasons(source,room,{...existing,...selection});
  const hasDoor=source.doors.some(door=>door.roomId===room.id||door.otherRoomId===room.id);
  const hasStair=source.levels?.length&&source.verticalConnections?.some(stair=>stair.from.roomId===room.id||stair.to.roomId===room.id);
  if(!hasDoor&&!hasStair)reasons.push('interior_authored_entry_required');
  const compound=!!(room.outline||room.partition||room.partitions?.length);
  if(compound&&(selection.circulation??existing?.circulation??'direct')==='furniture_detour')reasons.push('interior_compound_detour_pending');
  check(reasons.length===0,'map_room_selection_unsupported:'+room.id+':'+reasons.join(','));
  room.furnishing={...structuredClone(existing??{}),recipeId:selection.recipeId,
   ...(Object.hasOwn(selection,'entryDoorId')?{entryDoorId:selection.entryDoorId}:{}),
   ...(Object.hasOwn(selection,'circulation')?{circulation:selection.circulation}:{}),
   ...(Object.hasOwn(selection,'activityGroups')?{activityGroups:structuredClone(existing?.activityGroups??selection.activityGroups)}:{})};
  validateInteriorSelection(room);
 }
 return {document:source};
}

export async function createRoomDesignProposal(document,selections,{id}={}){
 check(typeof id==='string'&&/^[a-f0-9]{32}$/.test(id),'room_design_proposal_id_invalid');
 const source=clean(document),rooms=structuredClone(selections);applyRoomDesignSelections(source,rooms);
 return {schema:'ai.native.room_design_proposal.v1',id,baseDigest:await roomDesignDocumentDigest(source),
  mapId:source.id,baseRevision:source.revision,rooms,status:'pending_author_review',...boundary};
}

function validateProposalEnvelope(proposal){
 check(plain(proposal)&&Object.keys(proposal).length===proposalKeys.length&&
  Object.keys(proposal).every(key=>proposalKeys.includes(key))&&proposalKeys.every(key=>Object.hasOwn(proposal,key)),
  'room_design_proposal_envelope_invalid');
 check(proposal.schema==='ai.native.room_design_proposal.v1'&&proposal.status==='pending_author_review'&&
  typeof proposal.id==='string'&&/^[a-f0-9]{32}$/.test(proposal.id)&&
  typeof proposal.baseDigest==='string'&&/^[a-f0-9]{64}$/.test(proposal.baseDigest)&&
  Number.isSafeInteger(proposal.baseRevision)&&proposal.baseRevision>=0,
  'room_design_proposal_envelope_invalid');
 for(const key of Object.keys(boundary))check(proposal[key]===false,'room_design_proposal_authority_invalid');
}
export async function applyRoomDesignProposal(document,input){
 const proposal=structuredClone(input);validateProposalEnvelope(proposal);
 const source=clean(document);
 check(source.id===proposal.mapId&&source.revision===proposal.baseRevision&&
  await roomDesignDocumentDigest(source)===proposal.baseDigest,'room_design_proposal_stale');
 const result=applyRoomDesignSelections(source,proposal.rooms);
 return {...result,changedRoomIds:proposal.rooms.filter(selection=>{
  const before=source.rooms.find(room=>room.id===selection.roomId),after=result.document.rooms.find(room=>room.id===selection.roomId);
  return canonical(before.furnishing??null)!==canonical(after.furnishing??null);
 }).map(selection=>selection.roomId),...boundary};
}

// Loading an explicitly selected ticket adds editor history. Permit only
// that metadata delta; all design content remains bound to the exact source.
export async function prepareRoomDesignProposalReview(current,proposal,sourceDocument=current){
 const loaded=clean(current),source=clean(sourceDocument),snapshot=structuredClone(proposal);
 await applyRoomDesignProposal(source,snapshot);
 const content=document=>{const result=structuredClone(document);delete result.revision;delete result.history;return canonical(result);};
 check(content(loaded)===content(source),'room_design_proposal_loaded_source_mismatch');
 return {proposal:snapshot,loadedDigest:await roomDesignDocumentDigest(loaded)};
}
export async function acceptRoomDesignProposalReview(current,review){
 check(plain(review)&&plain(review.proposal)&&typeof review.loadedDigest==='string','room_design_proposal_review_invalid');
 const snapshot=structuredClone(review),source=clean(current);validateProposalEnvelope(snapshot.proposal);
 check(source.id===snapshot.proposal.mapId&&await roomDesignDocumentDigest(source)===snapshot.loadedDigest,'room_design_proposal_stale');
 return {...applyRoomDesignSelections(source,snapshot.proposal.rooms),...boundary};
}
