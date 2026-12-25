// One explicit authoring policy, shared by generation and the editor.
// This is allocation of real fixed shadow slots, not dynamic GPU scheduling.
export const SHADOW_PREFERENCES=['auto','priority','architectural'];
// Relative artistic controls, not calibrated CCT/lux or a second light solver.
export const LIGHTING_TONES=[{id:'theme',label:'按房间主题自动',color:null},{id:'warm',label:'暖色 · 温暖',color:[1,.76,.46]},{id:'neutral',label:'中性 · 清晰',color:[1,.95,.88]},{id:'cool',label:'冷色 · 清冷',color:[.65,.8,1]}];
export function validateLightingSettings(room){
 const s=room.furnishing?.lighting;if(s===undefined)return;
 if(!s||typeof s!=='object'||Array.isArray(s)||Object.keys(s).some(k=>!['tone','intensityScale','targetPartId'].includes(k))||
  (s.tone!==undefined&&!LIGHTING_TONES.some(t=>t.id===s.tone))||
  (s.intensityScale!==undefined&&(!Number.isFinite(s.intensityScale)||s.intensityScale<.25||s.intensityScale>1.5))||
  (s.targetPartId!==undefined&&(typeof s.targetPartId!=='string'||!s.targetPartId.length||s.targetPartId.length>160)))
  throw Error('lighting_design_invalid:'+room.id+': 照明设置无效；亮度需为主题默认的 25%–150%，目标必须是本房间活动物件，不接受世界坐标。');
}
export function setLightingSetting(room,key,value){
 if(!room?.furnishing)throw Error('lighting_theme_required: 请先选择房间装修主题。');
 const lighting={...room.furnishing.lighting};
 if(value===undefined||(key==='tone'&&value==='theme')||(key==='intensityScale'&&value===1))delete lighting[key];else lighting[key]=value;
 validateLightingSettings({...room,furnishing:{...room.furnishing,lighting}});
 if(Object.keys(lighting).length)room.furnishing.lighting=lighting;else delete room.furnishing.lighting;
}
export function resolveLightingSettings(room,recipe){
 validateLightingSettings(room);const s=room.furnishing?.lighting??{},tone=LIGHTING_TONES.find(t=>t.id===(s.tone??'theme'));
 return {colorLinear:[...(tone.color??recipe.colorLinear)],intensityRelative:recipe.intensityRelative*(s.intensityScale??1),
  authoring:{tone:tone.id,intensityScale:s.intensityScale??1,targetChoice:s.targetPartId?'author_activity':'theme_activity',defaultsApplied:!Object.keys(s).length},
  designLabel:`${tone.label} / ${Math.round((s.intensityScale??1)*100)}% 主题亮度`};
}
export function allocateFixtureShadows(fixtures,rooms,capacity=2){
 const ids=new Set(),rank=new Map(rooms.map((r,i)=>[r.id,i]));
 const rows=fixtures.map(f=>{
  const room=rooms.find(r=>r.id===f.roomId),preference=room?.furnishing?.shadowPreference??'auto';
  if(!room||ids.has(f.id)||!SHADOW_PREFERENCES.includes(preference))throw Error('fixture_shadow_selection_invalid:'+f.id);
  ids.add(f.id);return {fixturePartId:f.id,roomId:f.roomId,preference:preference==='priority'&&f.lightingRole&&f.lightingRole!=='main'?'auto':preference,supplemental:!!f.lightingRole&&f.lightingRole!=='main'};
 });
 const priority=rows.filter(r=>r.preference==='priority');
 if(priority.length>capacity)throw Error('fixture_shadow_priority_conflict: '+priority.map(r=>rooms.find(x=>x.id===r.roomId).name??r.roomId).join('、')+'；优先投影灯 '+priority.length+' 盏，当前最多 '+capacity+' 盏。请将部分房间改为自动或仅建筑遮挡；未删除灯具。');
 const candidates=rows.filter(r=>r.preference!=='architectural').sort((a,b)=>(b.preference==='priority')-(a.preference==='priority')||a.supplemental-b.supplemental||rank.get(a.roomId)-rank.get(b.roomId)||a.fixturePartId.localeCompare(b.fixturePartId));
 const selected=new Set(candidates.slice(0,capacity).map(r=>r.fixturePartId));
 return rows.map(r=>({...r,castShadows:selected.has(r.fixturePartId),reason:selected.has(r.fixturePartId)?(r.preference==='priority'?'author_priority':'automatic_room_order'):r.preference==='architectural'?'author_architectural_only':'budget_architectural_only'}));
}
export function shadowAllocationLabel(light){
 return light.castShadows?'精细家具投影':light.reason==='author_architectural_only'?'仅建筑遮挡（作者选择）':'仅建筑遮挡（投影预算不足）';
}
