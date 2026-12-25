import {open} from 'node:fs/promises';
import {resolve,isAbsolute} from 'node:path';
import {createHash} from 'node:crypto';
import {validateHostConfig} from './config.mjs';
import {reasoningRoute} from './reasoning.mjs';
import {createConfiguredProvider} from './provider.mjs';
import {createSidecar} from '../sidecar.mjs';
import {createMapDesignPlugin} from '../plugins/map-design.mjs';
import {createMapProductPlugin} from '../plugins/map-product.mjs';
import {isMapConversationPlugin} from '../plugins/map-conversation.mjs';
import {isEditorPropertyPlugin} from '../plugins/editor-session-property.mjs';
import {validateWorkspaceDomain,createWorkspaceDescriptionPlugin} from './workspace-capabilities.mjs';

// Profile choice is application-owned, not a tool/model parameter. Each host
// owns one route; a different route gets a different host/session composition.
export function selectHostProfile(raw,selected){
  if(raw?.schema==='ai.native.agent_host_config.v1'){
    if(selected!==undefined)throw Error('profile_not_defined_in_single_host_config');
    return {profile:null,config:validateHostConfig(raw)};
  }
  if(!raw||raw.schema!=='ai.native.agent_host_profiles.v1'||Object.keys(raw).some(key=>!['schema','profiles','defaultProfile'].includes(key)))throw Error('host_profiles_invalid');
  const profiles=raw.profiles;
  if(!profiles||typeof profiles!=='object'||Array.isArray(profiles)||Object.getPrototypeOf(profiles)!==Object.prototype)throw Error('host_profiles_invalid');
  const names=Object.keys(profiles);
  if(names.length<1||names.length>8||names.some(name=>!/^[A-Za-z][A-Za-z0-9_-]{0,47}$/.test(name)||['constructor','prototype','__proto__'].includes(name)))throw Error('host_profiles_invalid');
  const name=selected??raw.defaultProfile;
  if(typeof name!=='string'||!Object.hasOwn(profiles,name))throw Error('host_profile_selection_required');
  if(raw.defaultProfile!==undefined&&!Object.hasOwn(profiles,raw.defaultProfile))throw Error('host_default_profile_invalid');
  // Validate every declared profile, but do not resolve its credentials or
  // install other providers. Invalid/unselected entries cannot hide permissions.
  const approved=new Map(names.map(key=>[key,validateHostConfig(profiles[key])]));
  return {profile:name,config:approved.get(name)};
}

export async function readProfileConfig(path,profile){
  if(typeof path!=='string'||!path)throw Error('host_config_path_required');
  let handle;
  try{
    handle=await open(resolve(path),'r');
    const bytes=Buffer.alloc(131_073);let count=0;
    while(count<bytes.length){
      const {bytesRead}=await handle.read(bytes,count,bytes.length-count,count);
      if(bytesRead===0)break;count+=bytesRead;
    }
    if(count>131_072)throw Error('host_config_budget_exceeded');
    let raw;try{raw=JSON.parse(bytes.subarray(0,count).toString('utf8').replace(/^\uFEFF/,''));}catch{throw Error('host_config_json_invalid');}
    return selectHostProfile(raw,profile);
  }catch(error){
    if(error?.message?.startsWith('host_')||error?.message?.startsWith('profile_')||error?.message?.startsWith('provider_')||error?.message?.endsWith('_invalid')||error?.message?.endsWith('_unknown_field')||error?.message?.endsWith('_missing_field'))throw error;
    throw Error('host_config_read_failed');
  }finally{await handle?.close();}
}

export async function createConfiguredSidecar({configPath,profile,projectRoot,onEvent,resolveCredential,fetchImpl,mapProductAdapter,mapConversation,editorProperties,workspaceDomain}={}){
  if(typeof projectRoot!=='string'||!isAbsolute(projectRoot))throw Error('project_root_must_be_absolute');
  if(workspaceDomain!==undefined)validateWorkspaceDomain(workspaceDomain);
  if(workspaceDomain!==undefined&&workspaceDomain!=='map'&&(mapProductAdapter!==undefined||mapConversation!==undefined))throw Error('workspace_domain_map_plugin_disallowed');
  if(mapConversation!==undefined&&!isMapConversationPlugin(mapConversation))throw Error('map_conversation_trusted_plugin_required');
  if(mapConversation&&mapProductAdapter)throw Error('map_workflow_single_owner_required');
  if(editorProperties!==undefined&&!isEditorPropertyPlugin(editorProperties))throw Error('editor_property_trusted_plugin_required');
  const selected=await readProfileConfig(configPath,profile);
  const config=selected.config,adapter=createConfiguredProvider(config,{resolveCredential,fetchImpl});
  const providerBinding=createHash('sha256').update(JSON.stringify({protocol:config.provider.protocol,endpoint:config.provider.endpoint})).digest('hex');
  const domainPlugins=workspaceDomain!==undefined&&workspaceDomain!=='map'?[createWorkspaceDescriptionPlugin(workspaceDomain)]:
    [createMapDesignPlugin(),...(mapProductAdapter?[createMapProductPlugin({adapter:mapProductAdapter})]:[]),...(mapConversation?[mapConversation]:[])];
  // An application may bind this independent Editor plugin to another owned
  // preview later. Workspace-domain names alone never enable native writes.
  if(editorProperties)domainPlugins.push(editorProperties);
  const sidecar=await createSidecar({projectRoot,adapter,provider:config.provider.id,model:config.provider.model,
    reasoningEffort:config.provider.reasoningEffort,
    maxSteps:config.budgets.maxSteps,timeoutMs:config.budgets.timeoutMs,maxTokens:config.budgets.maxTokens,
    persistence:config.persistence,providerBinding,plugins:domainPlugins,
    offlineDraftAuthoring:mapProductAdapter!==undefined||mapConversation!==undefined,
    nativePreview:(mapProductAdapter??mapConversation)?.supportsNativePreview===true,
    nativeEditorProperties:editorProperties!==undefined,onEvent});
  return {...sidecar,profile:selected.profile,...(workspaceDomain===undefined?{}:{workspaceDomain}),
    registeredToolNames:Object.freeze(domainPlugins.flatMap(plugin=>plugin.tools.map(tool=>tool.name))),
    route:{provider:config.provider.id,model:config.provider.model,protocol:config.provider.protocol,
      ...reasoningRoute(config.provider.id,config.provider.model,config.provider.reasoningEffort)}};
}
