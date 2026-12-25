// Shared authoring catalog. Explicit reusable designs, not keyword inference.
import {SHADOW_PREFERENCES,validateLightingSettings} from './lighting-plan.mjs';
import {validateActivityGroups} from './activity-groups.mjs';
import {purposeOutcome} from './purpose-outcome.mjs';
export const INTERIOR_RECIPES=Object.freeze([
 {id:'classical-reading.v1',label:'古典阅览室 · 藏书、阅读与建筑装修',subject:'library_reading',
  description:'书墙 + 阅读工作组 + 木地板、墙裙、檐线、格栅顶 + 局部阅读光。保留门与主通道。'},
 {id:'estate-kitchen.v1',label:'宅邸厨房 · 烹饪、备料与出餐',subject:'cooking_service',
  description:'沿墙烹饪与备料组 + 入口旁出餐 + 墙地顶颜色和工作光。暂不包含器具、食物和厨房专用建筑饰面。'},
 {id:'case-shared-reading.v1',label:'案例方案 · 公共阅览分区',subject:'library_reading',
  description:'先安排多组桌凳工作区，再安排左右取书带；绿墙木饰面。来自案例关系，不是参考图复刻；坐姿与额外提示待验。'},
 {id:'case-private-study.v1',label:'案例方案 · 私人工作书房',subject:'library_reading',
  description:'一个深部工作组与侧方书墙；暖红木饰面。不同于公共阅览阵列；不自动增加壁炉和扶手椅。'},
 {id:'case-service-kitchen.v1',label:'案例方案 · 完整厨务工作组',subject:'cooking_service',
  description:'储藏、清洗、备料、炉具成组，中部备料与入口出餐分区；浅色墙裙与石砖地。无厨务交互，必需组放不下会明确报错。'}
]);
// Selection and import must describe the SAME executable shell contract.
// Layered selection uses the SAME composed pipeline as import, never a planar
// fallback. Selection eligibility is not proof of physical/layout feasibility.
export function interiorStructureSupportReasons(document,room,selection=room.furnishing){
 const reasons=[];
 if(room.environment==='outdoor')reasons.push('interior_indoor_required');
 if(document.levels?.length){
  if(document.rooms.some(r=>r.partition||r.partitions?.length))reasons.push('interior_composition_partition_pending');
  if((selection?.circulation??'direct')!=='direct')reasons.push('interior_composition_detour_pending');
  if(selection?.recipeId==='estate-kitchen.v1')reasons.push('interior_composition_recipe_pending');
  if(purposeOutcome(document).status!=='not_requested')reasons.push('interior_composition_activity_pending');
 }
 return reasons;
}
export function validateInteriorSelection(room){
 const s=room.furnishing;if(s===undefined)return;
 if(!s||Array.isArray(s)||Object.keys(s).some(k=>!['recipeId','entryDoorId','circulation','shadowPreference','lighting','activityGroups'].includes(k))||
  !INTERIOR_RECIPES.some(r=>r.id===s.recipeId)||
  (s.circulation!==undefined&&!['direct','furniture_detour'].includes(s.circulation))||
  (s.entryDoorId!==undefined&&typeof s.entryDoorId!=='string')||
  (s.shadowPreference!==undefined&&!SHADOW_PREFERENCES.includes(s.shadowPreference)))throw Error('装修配方无效或版本不支持；不能静默丢弃装修要求。');
 validateLightingSettings(room);
 if(Object.hasOwn(s,'activityGroups'))validateActivityGroups(s.activityGroups,{subject:INTERIOR_RECIPES.find(r=>r.id===s.recipeId).subject,circulation:s.circulation??'direct'});
}
export function setInteriorRecipe(room,recipeId){
 if(!recipeId){delete room.furnishing;return;}
 const selection={...room.furnishing,recipeId};
 validateInteriorSelection({...room,furnishing:selection});
 room.furnishing=selection;
}
export function interiorSummary(sketch){
 const chosen=sketch.rooms.filter(r=>r.furnishing);
 const unsupported=chosen.filter(r=>interiorStructureSupportReasons(sketch,r).length);
 if(unsupported.length)return `「${unsupported.map(r=>r.name).join('、')}」已保存装修要求，但当前配方与室外、隔墙、额外绕行或活动条件的组合尚不支持。请查看导入预检的具体房间原因。这是工具能力缺口，原图不改；可继续绘制和保存，不能据此宣称能导入装修。`;
 return chosen.length?`${chosen.length} 个房间选择自动装修。保存后正常导入即可生成候选，不需另写方案。额外提示仍待 AI 语义复核；静态候选不是物理或美术通过。`:
  '选择房间后可指定可复用装修配方。未选配方的房间保持白盒，普通文字不会被关键词强行套模板。';
}
