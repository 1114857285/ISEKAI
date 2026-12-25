// Shared authoring/design policy. These are bounded reusable design defaults,
// NOT a natural-language understanding score or a Runtime pass.
export function validatePartitionDesign(w){
 if(w.description!==undefined&&(typeof w.description!=='string'||w.description.length>2000))throw Error('隔离描述须为不超过 2000 字的文字。');
 if(w.representation!==undefined&&!['theme_auto','solid_wall'].includes(w.representation))throw Error('未知隔离表现方式。');
}
const recipes={
 kitchen_counter:{label:'厨务家具组合分区',height:1.05,depth:.65,reason:'按线长组合储物柜、短备料台与餐车；每件独立，不拉伸成一整条长柜。'},
 reading_storage:{label:'阅读家具组合分区',height:1.2,depth:.45,reason:'按线长组合开放书柜与低储物柜；不同物件共同组织走位，不用通高墙割断视线。'},
 neutral_storage:{label:'低储物柜分区',height:1.05,depth:.55,reason:'用途未明确，采用可修订的低储物柜假设；不编造具体活动。'}
};
export function resolvePartitionDesign(room,w){
 validatePartitionDesign(w);
 const description=(w.description??'').trim(),auto=w.representation==='theme_auto';
 const result={roomId:room.id,partitionId:w.id,description,roomPrompt:room.purpose??'',
  source:'legacy_authored_wall',kind:'solid_wall',label:'作者实体墙',height:w.height,thickness:w.thickness,
  reason:'保留已有墙；不会因为升级或房间主题而自动替换。',assumptions:[],unresolved:[],
  movementIntent:'block_direct_crossing',sightIntent:'unspecified',runtimeVerified:false,semanticCoverageVerified:false};
 if(!auto){
  if(description&&!/^(实体墙|实墙|保留实体墙|solid wall)[。.!！]?$/i.test(description))result.unresolved.push('实体墙模式下的描述需要语义设计；未将其当作已实现的外观。');
  return result;
 }
 result.source=description?'wall_description':'room_theme_default';
 // Only explicit, narrow requests can be executed without a semantic designer.
 // In particular, negation or mixed requirements must never become a substring match.
 const explicit=[
  [/^(实体墙|实墙|保留实体墙|solid wall)[。.!！]?$/i,'solid_wall'],
  [/^(矮书柜|低书柜|矮书柜分区|low bookcase)[。.!！]?$/i,'reading_storage'],
  [/^(备料柜台|备料台|厨房柜台|备料柜台分区|餐车与柜子组合|餐车和柜子组合|prep counter)[。.!！]?$/i,'kitchen_counter'],
  [/^(低储物柜|矮储物柜|低储物柜分区|low storage)[。.!！]?$/i,'neutral_storage']
 ];
 let kind=description?explicit.find(([re])=>re.test(description))?.[1]:null;
 if(description&&!kind)return {...result,kind:'needs_design',label:'需要设计解释',reason:'原描述已保留；当前重复构造目录不能完整解释它，不擅自改成墙或忽略否定要求。',unresolved:['请由 AI 解释这条描述并扩展共享设计规则；也可明确选择已有表现方式。']};
 if(kind==='solid_wall')return {...result,reason:'墙的明确描述优先于房间默认主题。'};
 if(!kind){
  const recipe=room.furnishing?.recipeId??'',context=`${room.name??''} ${room.purpose??''}`;
  const kitchen=/kitchen/.test(recipe)||/厨房|備料|备料|烹饪|kitchen/i.test(context);
  const reading=/reading|study/.test(recipe)||/书房|閱覽|阅览|图书|資料室|资料室|library|study/i.test(context);
  if(/不要|不能|禁止|不得|without|must not|\bno\b/i.test(context))return {...result,kind:'needs_design',label:'需核对房间限制',reason:'房间提示包含限制条件，当前默认选择不能证明没有违反它。',unresolved:['由 AI 核对原房间限制后，为此隔离指定表现；原限制不会被删除。']};
  if(kitchen&&reading)return {...result,kind:'needs_design',label:'主题存在歧义',reason:'厨房与阅读用途同时出现，不能替作者决定哪种分区。',unresolved:['为这条隔离线写一句具体描述，或由 AI 结合上下文决定。']};
  // Free room text is a documented default hypothesis, never "all prompt
  // requirements met". Conflicts and prohibitions require semantic review.
  kind=kitchen?'kitchen_counter':reading?'reading_storage':'neutral_storage';
 }
 const profile=recipes[kind];
 return {...result,...profile,kind,thickness:Math.max(w.thickness,profile.depth),sightIntent:'standing_over_divider',
  assumptions:[description?'明确短描述选中了构造类型，未验证美术质量。':'根据房间用途选择的可修订默认值；额外提示仍需语义复核。',
   '高度采用当前低柜配方；厚度至少容纳该柜体，实际占地进入门口/地板预检。'],unresolved:kind==='neutral_storage'?['房间用途尚未明确，当前为中性低柜假设。']:[]};
}
export function effectivePartition(room,w){
 const design=resolvePartitionDesign(room,w);
 return {...w,height:design.height,thickness:design.thickness};
}
export function requirePartitionDesign(room,w){
 const d=resolvePartitionDesign(room,w);
 if(d.kind==='needs_design'||(d.kind==='solid_wall'&&d.unresolved.length))throw Error(`partition_design_unresolved:${room.id}:${w.id}:${d.reason} ${d.unresolved.join(' ')}`);
 return d;
}
// Relative low-poly construction, not an invisible collider behind visual props.
// Each blocking body is itself visible. No world endpoints or scale shrinking.
export function partitionModules(binding,design){
 const L=binding.length;if(L<.8)throw Error(`partition_design_too_short:${binding.roomId}:${binding.partitionId}:隔离线不足 0.8m，无法构成当前家具；未把它拉长。`);
 // Project recipe, not an architectural standard. Gap is intentionally below
 // calibrated walking width; actual physics is still required, not certified here.
 const count=Math.ceil(L/1.5),gap=.1;
 if(count>1&&binding.minimumPhysicalWidth!==null&&gap>=binding.minimumPhysicalWidth)throw Error('partition_design_gap_exceeds_calibration:家具间隙不能比角色有效宽度更宽；未用隐藏墙补洞。');
 const width=(L-(count-1)*gap)/count;
 const pattern=design.kind==='kitchen_counter'?['storage_cabinet','prep_station','service_cart']:design.kind==='reading_storage'?['bookcase','storage_cabinet','bookcase']:['storage_cabinet'];
 return Array.from({length:count},(_,i)=>({id:i===0?binding.obstaclePartId:binding.obstaclePartId+'-unit-'+i,
  kind:pattern[i%pattern.length],width,center:-L/2+width/2+i*(width+gap),gapAfter:i<count-1?gap:0}));
}
export function partitionAssembly(room,w,binding,floor){
 const design=requirePartitionDesign(room,w),id=binding.obstaclePartId;
 const root={partId:id,anchorPartId:binding.supportPartId,relation:'offset_from',semanticRole:'secondary_space_partition',colorRole:'prop_wood',
  size:[binding.length,design.height,design.thickness],
  offset:[binding.center[0]-binding.supportCenter[0],(floor.size[1]+design.height)/2,-(binding.center[1]-binding.supportCenter[1])],
  rotationEulerRadians:[0,binding.yaw,0],collisionPolicy:'solid',traversalRole:'obstacle'};
 if(design.kind==='solid_wall')return {parts:[root],design};
 const modules=partitionModules(binding,design),parts=[],c=Math.cos(binding.yaw),s=Math.sin(binding.yaw),t=design.thickness;
 for(const unit of modules){
  const h=unit.kind==='bookcase'?design.height:unit.kind==='service_cart'?.9:unit.kind==='prep_station'?1.05:.9,L=unit.width,depth=unit.kind==='service_cart'?Math.min(t,.5):t;
  const piece=(suffix,size,x,y,z,color='prop_wood',solid=true)=>parts.push({partId:unit.id+suffix,anchorPartId:binding.supportPartId,relation:'offset_from',
   offset:[root.offset[0]+(unit.center+x)*c+z*s,floor.size[1]/2+y,root.offset[2]-(unit.center+x)*s+z*c],size,
   rotationEulerRadians:[0,binding.yaw,0],semanticRole:suffix?'themed_partition_detail':'themed_partition_body',colorRole:color,
   collisionPolicy:solid?'solid':'visual_only',traversalRole:solid?'obstacle':'none'});
  if(unit.kind==='service_cart'){
   // Open tray/cart: real tray and frames block a standing capsule. There is
   // no invisible box spanning this cart or the spaces between furniture.
   piece('',[L,.1,depth],0,.45,0,'structural_wall');
   piece('-top',[L,.08,depth],0,h-.04,0,'structural_wall');
   for(const side of [-1,1]){
    piece('-frame-'+side,[.06,h-.16,depth],side*(L/2-.03),h/2,0);
    for(const z of [-1,1])piece('-wheel-'+side+'-'+z,[.12,.16,.08],side*(L/2-.1),.08,z*(depth/2-.05),'prop_wood',false);
   }
  }else{
   const bodyHeight=unit.kind==='bookcase'?.62:h-.08;
   piece('',[L,bodyHeight,depth-.1],0,bodyHeight/2,0);
   piece('-top',[L,.08,depth],0,h-.04,0,unit.kind==='prep_station'?'structural_wall':'prop_wood');
   for(const side of [-1,1])piece('-panel-'+side,[L-.04,bodyHeight-.14,.05],0,bodyHeight/2,side*(depth/2-.025),'structural_wall');
   if(unit.kind==='bookcase'){
    for(const side of [-1,1])piece('-side-'+side,[.06,h-bodyHeight,depth],side*(L/2-.03),(h+bodyHeight)/2,0);
    piece('-back',[L,h-bodyHeight,.06],0,(h+bodyHeight)/2,-depth/2+.03);
    for(const side of [-1,1])piece('-books-'+side,[Math.min(.22,L*.2),.3,depth*.55],side*L*.23,bodyHeight+.16,0,side<0?'character_cloth':'structural_wall',false);
   }
  }
 }
 return {parts,design,modules};
}
