// Browser/Agent/compiler shared authoring vocabulary. Modules express purpose
// and room-relative placement, never final coordinates, assets or authority.
const walls=Object.freeze(['left_wall','right_wall','opposite_wall']);
export const ACTIVITY_GROUP_MODULES=Object.freeze([
 {id:'book-storage.v1',label:'藏书组',subject:'library_reading',placements:walls,lightTarget:false,order:30},
 {id:'reading-workcell.v1',label:'阅读工作组',subject:'library_reading',placements:Object.freeze(['middle','deep']),lightTarget:true,order:10},
 {id:'kitchen-workline.v1',label:'厨务工作线',subject:'cooking_service',placements:walls,lightTarget:true,order:0},
 {id:'prep-island.v1',label:'备料岛',subject:'cooking_service',placements:Object.freeze(['middle','deep']),lightTarget:true,order:10},
 {id:'entry-service.v1',label:'入口出餐组',subject:'cooking_service',placements:Object.freeze(['entry_side']),lightTarget:false,order:40}
].map(Object.freeze));
export const ACTIVITY_GROUP_PLACEMENTS=Object.freeze([
 {id:'left_wall',label:'入口左侧墙'}, {id:'right_wall',label:'入口右侧墙'}, {id:'opposite_wall',label:'入口对面墙'},
 {id:'middle',label:'房间中部'}, {id:'deep',label:'房间深部'}, {id:'entry_side',label:'入口旁'}
].map(Object.freeze));
const plain=value=>value!==null&&typeof value==='object'&&!Array.isArray(value);
const fail=(value,code,text)=>{if(!value)throw Error(code+': '+text);};
export function validateActivityGroups(groups,{subject,circulation='direct'}={}){
 fail(Array.isArray(groups)&&groups.length>=1&&groups.length<=8,'activity_groups_budget_invalid','功能组合需要 1–8 组；恢复默认请移除 activityGroups 字段。');
 fail(circulation==='direct','activity_groups_circulation_unsupported','功能组合当前只支持保留直通带；主题家具绕行请使用原配方默认。');
 const ids=new Set();let total=0;
 for(const group of groups){
  fail(plain(group)&&Object.keys(group).length===4&&['id','moduleId','count','placement'].every(key=>Object.hasOwn(group,key)),
   'activity_group_arguments_invalid','每组只允许 id、moduleId、count 和 placement；不接受世界坐标、资产或执行指令。');
  fail(typeof group.id==='string'&&/^[a-z][a-z0-9-]{0,31}$/.test(group.id)&&!ids.has(group.id),
   'activity_group_id_invalid','每组需要唯一且稳定的英文 ID。');ids.add(group.id);
  const module=ACTIVITY_GROUP_MODULES.find(item=>item.id===group.moduleId);
  fail(module,'activity_group_module_unknown','未发布的功能模块：'+String(group.moduleId));
  fail(module.subject===subject,'activity_group_subject_conflict','功能模块与房间主题不符：'+module.label);
  fail(module.placements.includes(group.placement),'activity_group_placement_invalid','该模块不支持所选位置：'+module.label);
  fail(Number.isSafeInteger(group.count)&&group.count>=1&&group.count<=4,'activity_group_count_invalid','每组数量须为 1–4。');total+=group.count;
 }
 fail(total<=16,'activity_groups_total_count_exceeded','全房间功能组实例总数最多 16；没有自动删减。');
 return structuredClone(groups);
}
export function activityGroupsEquivalent(a,b){
 if(!Array.isArray(a)||!Array.isArray(b))return false;
 const canonical=rows=>JSON.stringify(rows.map(({id,moduleId,count,placement})=>({id,moduleId,count,placement})).sort((x,y)=>x.id.localeCompare(y.id)));
 return canonical(a)===canonical(b);
}
