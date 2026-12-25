// Bounded author language, not keyword-based room-name inference. No LLM, no
// geometry writes. Only explicit clauses opt into a resource hand-in.
export function purposeOutcome(sketch){
 const sources=[],destinations=[],findings=[];
 for(const room of sketch.rooms){
  const text=room.purpose??'',clauses=[...text.matchAll(/(?:^|[；;。\n])\s*(提供【([^【】\n]{1,40})】|需要【([^【】\n]{1,40})】完成【([^【】\n]{1,60})】)\s*(?=$|[；;。\n])/g)];
  const remainder=text.replace(/(?:^|[；;。\n])\s*(提供【[^【】\n]{1,40}】|需要【[^【】\n]{1,40}】完成【[^【】\n]{1,60}】)\s*(?=$|[；;。\n])/g,'');
  if(/(?:提供|需要|完成)【/.test(remainder))findings.push(`${room.name}：活动语句不完整。使用“提供【物品】”或“需要【物品】完成【事项】”，以分号隔开其它描述。`);
  for(const c of clauses){
   const resource=(c[2]??c[3]).trim();
   if(!resource||(c[4]!==undefined&&!c[4].trim())){findings.push(`${room.name}：资源或事项不能为空。`);continue;}
   const entry={roomId:room.id,roomName:room.name,resource,purpose:text};
   if(c[2]!==undefined)sources.push(entry);else destinations.push({...entry,completion:c[4].trim()});
  }
 }
 const requested=sources.length+destinations.length>0||findings.length>0;
 if(requested){
  if(sources.length!==1)findings.push('一个活动必须有且只有一个明确的提供空间。');
  if(destinations.length!==1)findings.push('一个活动必须有且只有一个明确的完成空间。');
  if(sources.length===1&&destinations.length===1){
   if(sources[0].resource!==destinations[0].resource)findings.push('提供与需要的物品名称不同；不会自动猜测它们相同。');
   if(sources[0].roomId===destinations[0].roomId)findings.push('取得与完成必须位于不同空间。');
  }
 }
 const intent=requested&&!findings.length?{id:'purpose-resource-hand-in',resourceId:'purpose-resource',resourceName:sources[0].resource,source:sources[0],destination:destinations[0],mechanism:'collect_then_consume_once'}:null;
 return {schema:'ai.native.purpose_outcome_intent.v1',status:!requested?'not_requested':findings.length?'needs_authoring_clarification':'compiled_intent',mapId:sketch.id,sourceRevision:sketch.revision,intent,findings,runtimeVerified:false,actorPlaytestAuthorized:false};
}
