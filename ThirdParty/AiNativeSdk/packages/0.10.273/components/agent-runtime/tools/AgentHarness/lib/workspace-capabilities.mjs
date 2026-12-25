// Installation-owned capability registry. A domain is selected only through
// the private application API, never by model text, config or a tool override.
const definitions=Object.freeze({
  general:Object.freeze({domain:'general',label:'通用 Agent',available:true,conversation:true,
    executionAvailable:false,execution:'none',caption:'通用模型对话；尚未连接引擎执行工具。',attachmentsAvailable:false}),
  map:Object.freeze({domain:'map',label:'地图构建',available:true,conversation:true,
    executionAvailable:true,execution:'map_tools',caption:'源草图附件、确定性地图构建和所属原生预览；不是玩法验收。',attachmentsAvailable:true}),
  gameplay:Object.freeze({domain:'gameplay',label:'玩法设计',available:true,conversation:true,
    executionAvailable:false,execution:'not_connected',caption:'真实模型对话与玩法设计讨论；玩法执行适配器尚未接入。',attachmentsAvailable:false}),
});
export function validateWorkspaceDomain(domain){
  if(typeof domain!=='string'||!Object.hasOwn(definitions,domain))throw Error('workspace_domain_invalid');
  return domain;
}
export function describeWorkspaceCapability(domain,{mapLaneAvailable=true,mapLaneError='workspace_map_lane_unavailable'}={}){
  validateWorkspaceDomain(domain);
  if(typeof mapLaneAvailable!=='boolean')throw Error('workspace_capability_lane_invalid');
  if(typeof mapLaneError!=='string'||!/^[a-z][a-z0-9_]{1,127}$/.test(mapLaneError))throw Error('workspace_map_lane_error_invalid');
  const descriptor={...definitions[domain]};
  if(domain==='map'&&!mapLaneAvailable)Object.assign(descriptor,{available:false,executionAvailable:false,
    attachmentsAvailable:false,execution:'not_connected',errorCode:mapLaneError,
    caption:'地图绑定尚不可用（'+mapLaneError+'）；不妨碍通用对话和玩法设计讨论。'});
  return descriptor;
}
export function describeWorkspaceCapabilities({activeDomain='general',mapLaneAvailable=true,mapLaneError='workspace_map_lane_unavailable'}={}){
  validateWorkspaceDomain(activeDomain);
  return {schema:'ai.native.workspace_capabilities.v1',activeDomain,
    domains:Object.keys(definitions).map(domain=>describeWorkspaceCapability(domain,{mapLaneAvailable,mapLaneError})),apiCalled:false};
}
export function createWorkspaceDescriptionPlugin(domain){
  validateWorkspaceDomain(domain);
  if(domain==='map')throw Error('workspace_description_domain_invalid');
  const descriptor=Object.freeze(describeWorkspaceCapability(domain));
  // Distinct immutable plugin identity and description bind persisted sessions
  // to the selected domain using the existing upstream session fingerprint.
  const tool=Object.freeze({name:'workspace_describe',executionKind:'offline_read',
    description:domain==='gameplay'?'说明当前玩法设计讨论域的真实权限；本域未接入玩法执行，不控制角色、不改场景。':
      '说明当前通用对话域的真实权限；本域尚未连接引擎执行工具。',
    parameters:Object.freeze({type:'object',properties:Object.freeze({}),additionalProperties:false}),
    execute(input,{signal}={}){
      if(!input||typeof input!=='object'||Array.isArray(input)||Object.keys(input).length)throw Error('workspace_description_arguments_invalid');
      signal?.throwIfAborted();
      return {schema:'ai.native.workspace_description.v1',...descriptor,runtimeVerified:false,
        actorPlaytestAuthorized:false,productionSceneModified:false,humanAcceptanceVerified:false};
    }});
  return Object.freeze({id:'workspace-'+domain,version:'0.1.0',tools:Object.freeze([tool])});
}
