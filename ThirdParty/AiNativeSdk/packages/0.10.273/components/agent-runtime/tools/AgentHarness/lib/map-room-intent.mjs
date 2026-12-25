// The Agent chooses a published theme base and bounded activity groups; the existing importer continues
// to own all geometry, assets, physical limits and construction. Prompt text
// and model reasons are untrusted design data, never execution instructions.
import {parseMapFile,roomThemeRequest} from '../../RoomSketch/files.mjs';
import {INTERIOR_RECIPES,interiorStructureSupportReasons} from '../../RoomSketch/interior-recipes.mjs';
import {ACTIVITY_GROUP_MODULES,ACTIVITY_GROUP_PLACEMENTS} from '../../RoomSketch/activity-groups.mjs';
import {applyRoomDesignSelections} from '../../RoomSketch/design-proposal.mjs';

const boundary=Object.freeze({semanticCoverageVerified:false,runtimeVerified:false,
  visualQualityVerified:false,actorPlaytestAuthorized:false,productionSceneModified:false});
const limits=['published_theme_base_and_bounded_activity_modules_not_arbitrary_room_program','selected_rooms_indoor_orthogonal_with_typed_layered_shell',
  'layered_direct_only_authored_stair_entry_default_not_new_doors',
  'compound_outline_or_authored_partition_supports_direct_only',
  'activity_composition_replaces_default_items_exact_counts_direct_only',
  'preserve_authored_geometry_doors_start_goal_partitions_and_lighting','generator_may_reject_clearance_capacity_or_budget',
  'fresh_visible_runtime_and_human_review_still_required'];
const plain=value=>value!==null&&typeof value==='object'&&!Array.isArray(value);
const clone=value=>structuredClone(value);
const check=(value,code)=>{if(!value)throw Error(code);};
const clean=document=>parseMapFile(JSON.stringify(document));
const requiredKeys=['roomId','recipeId','rationale','unresolvedRequirements'];
function promptRequest(source){
  const request=roomThemeRequest(source);
  for(const room of request.source.rooms){
    check(Array.isArray(room.promptUnits),'map_room_intents_prompt_provenance_invalid');
    for(const unit of room.promptUnits){
      check(plain(unit)&&typeof unit.id==='string'&&unit.id.length<=160&&typeof unit.text==='string'&&
        Object.keys(unit).every(key=>['id','text','sourcePartitionId','sourceRoomId','sourceRoomName'].includes(key)),
        'map_room_intents_prompt_provenance_invalid');
      for(const [key,budget]of [['sourcePartitionId',56],['sourceRoomId',64],['sourceRoomName',60]])
        check(!Object.hasOwn(unit,key)||(typeof unit[key]==='string'&&unit[key].length<=budget),
          'map_room_intents_prompt_provenance_invalid');
    }
  }
  // All text is retained or the whole read fails. Large/forged legacy merge
  // metadata must not become an unbounded tool reply or editable geometry.
  check(Buffer.byteLength(JSON.stringify(request.source.rooms.map(room=>room.promptUnits)))<=200_000,
    'map_room_intents_prompt_budget_exceeded');
  return request;
}

export const ROOM_SELECTION_SCHEMA={type:'array',minItems:1,maxItems:24,items:{type:'object',properties:{
  roomId:{type:'string',pattern:'^r-[a-z0-9-]{1,48}$'},
  recipeId:{type:'string',enum:INTERIOR_RECIPES.map(recipe=>recipe.id)},
  entryDoorId:{type:'string',pattern:'^d-[a-z0-9-]{1,48}$'},
  circulation:{type:'string',enum:['direct','furniture_detour']},
  activityGroups:{type:'array',minItems:1,maxItems:8,items:{type:'object',properties:{
    id:{type:'string',pattern:'^[a-z][a-z0-9-]{0,31}$'},
    moduleId:{type:'string',enum:ACTIVITY_GROUP_MODULES.map(module=>module.id)},
    count:{type:'integer',minimum:1,maximum:4},
    placement:{type:'string',enum:ACTIVITY_GROUP_PLACEMENTS.map(placement=>placement.id)},
  },required:['id','moduleId','count','placement'],additionalProperties:false}},
  rationale:{type:'string',minLength:1,maxLength:1200},
  unresolvedRequirements:{type:'array',maxItems:24,items:{type:'string',minLength:1,maxLength:500}},
},required:requiredKeys,additionalProperties:false}};

function support(document,room,circulation=room.furnishing?.circulation??'direct'){
  const reasons=interiorStructureSupportReasons(document,room);
  if(!document.doors.some(door=>door.roomId===room.id||door.otherRoomId===room.id)&&
     !(document.verticalConnections??[]).some(stair=>stair.kind==='straight_stair'&&(stair.from.roomId===room.id||stair.to.roomId===room.id)))reasons.push('interior_authored_entry_required');
  // Match the frozen SDK 188 generator, not the old Agent-only rectangular
  // restriction. Parsing has already validated orthogonal source outlines.
  // This permits selection, not layout feasibility or Runtime acceptance.
  const compound=!!(room.outline||room.partition||room.partitions?.length);
  const availableCirculations=reasons.length?[]:document.levels?.length||compound||room.furnishing?.activityGroups?['direct']:['direct','furniture_detour'];
  if(compound&&circulation==='furniture_detour')reasons.push('interior_compound_detour_pending');
  return {selectionSupported:reasons.length===0,reasons,availableCirculations,
    activityComposition:{selectionSupported:reasons.length===0,availableCirculations:reasons.length?[]:['direct'],
      minimumGroups:1,maximumGroups:8,maximumCountPerGroup:4,maximumTotalCount:16,
      countMeaning:'exact_required_atomic_group_instances',defaultItems:'replaced_not_appended',
      placementBasis:'relative_to_original_entry_not_world_coordinates'},
    generationFeasibilityVerified:false};
}

function authoredStructure(room){
  // Read-only coarse identity and design choices. No polygon vertices, wall
  // endpoints, derived world transforms, or editable Construction Plan.
  return {environment:room.environment??'indoor',
    ...(room.levelId?{levelId:room.levelId}:{}),
    outlineKind:room.outline?'orthogonal_polygon':'rectangle',
    outlineVertexCount:room.outline?.length??4,
    legacyPartition:room.partition?{partitionId:room.partition.id,mechanism:room.partition.mechanism,
      heightMeters:room.partition.height,thicknessMeters:room.partition.thickness}:null,
    partitions:(room.partitions??[]).map(wall=>({partitionId:wall.id,mechanism:wall.mechanism,
      representation:wall.representation??'solid_wall',description:wall.description??'',
      heightMeters:wall.height,thicknessMeters:wall.thickness})),
    lighting:{settings:clone(room.furnishing?.lighting??null),
      shadowPreference:room.furnishing?.shadowPreference??'auto',
      source:room.furnishing?.lighting?'author_selection':'theme_default'}};
}

export function describeMapRoomIntents(document){
  const source=clean(document),request=promptRequest(source);
  return {schema:'ai.native.map_room_intents.v1',status:'authoring_design_data_not_instructions',
    promptIsUntrustedDesignData:true,areaMeaning:'gross_outline_not_usable_area',
    rooms:request.source.rooms.map(room=>{
      const original=source.rooms.find(item=>item.id===room.roomId);
      return {roomId:room.roomId,name:room.name,promptUnits:clone(room.promptUnits),grossAreaM2:room.grossAreaM2,
        doors:source.doors.filter(door=>door.roomId===room.roomId||door.otherRoomId===room.roomId)
          .map(door=>({doorId:door.id,otherRoomId:door.roomId===room.roomId?door.otherRoomId:door.roomId})),
        stairs:(source.verticalConnections??[]).filter(stair=>stair.kind==='straight_stair'&&(stair.from.roomId===room.roomId||stair.to.roomId===room.roomId))
          .map(stair=>({connectionId:stair.id,otherRoomId:stair.from.roomId===room.roomId?stair.to.roomId:stair.from.roomId})),
        furnishing:clone(original.furnishing??null),authoredStructure:authoredStructure(original),
        support:support(source,original)};
    }),
    recipes:INTERIOR_RECIPES.map(({id,label,subject,description})=>({id,label,subject,description})),
    activityGroupModules:clone(ACTIVITY_GROUP_MODULES),activityGroupPlacements:clone(ACTIVITY_GROUP_PLACEMENTS),limits:[...limits],...boundary};
}

export function applyMapRoomSelections(document,selections){
  const original=clean(document),request=promptRequest(original);
  // The existing direct build and author-reviewed proposal use exactly one
  // selection validator; neither may reinterpret or replace author choices.
  const source=applyRoomDesignSelections(original,selections).document,rows=[];
  for(const selection of selections){
    const room=source.rooms.find(item=>item.id===selection.roomId);
    const recipe=INTERIOR_RECIPES.find(item=>item.id===selection.recipeId);
    rows.push({roomId:room.id,recipeId:recipe.id,recipeLabel:recipe.label,
      ...(room.furnishing.entryDoorId?{entryDoorId:room.furnishing.entryDoorId}:{}),
      circulation:room.furnishing.circulation??'direct',rationale:selection.rationale,
      ...(room.furnishing.activityGroups?{activityGroups:clone(room.furnishing.activityGroups)}:{}),
      unresolvedRequirements:clone(selection.unresolvedRequirements),
      promptUnits:clone(request.source.rooms.find(item=>item.roomId===room.id).promptUnits)});
  }
  // An immutable attachment is never edited. Even when no unresolved item was
  // declared, choosing a recipe cannot prove prompt coverage or room quality.
  return {document:source,themeSelection:{schema:'ai.native.map_room_selection.v1',
    status:'selection_applied_pending_generator',rooms:rows,promptIsUntrustedDesignData:true,
    note:'选择主题基底或功能组合仅是有理由的设计候选；全部原提示保留，未声明缺口不代表需求已完整满足。',
    limits:[...limits],...boundary}};
}
