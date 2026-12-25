// Host-owned observed targets over one existing map task. This is neither a
// native command surface nor a source of permission from model-supplied JSON.
import {randomBytes,createHash} from 'node:crypto';
import {isAbsolute} from 'node:path';
import {isMapTaskService} from './map-task-service.mjs';

const installed=new WeakSet(),fixtures=new WeakSet();
const lifetimeMs=120_000,maxTargets=128,maxSessions=16;
const fields=['colorLinear','radiusMeters','intensityRelative','enabled','castShadows'];
const materialKeys=['baseColorLinear','roughness','metallic'];
const materialJournalFields=['color.x','color.y','color.z','roughness','metallic'];
const surfaceContextKeys=['schema','sessionId','documentRevision','planSha256','surfaces','pixelAttribution','renderedVisibility','boundsOnly'];
const publicSurfaceContextKeys=['schema','surfaces','pixelAttribution','renderedVisibility','boundsOnly'];
const surfaceKeys=['partId','displayName','renderKind','semanticRole','semanticRoleSource','materialEditable','worldBounds','surfaceType','surfaceTypeSource','traversalRole','pixelAttribution','renderedVisibility'];
export const editorSurfaceTypes=Object.freeze(['walkable_support','structural_wall','roof','portal_frame','architectural_finish','furniture','decoration','point_light','unknown']);
const targetContextKeys=['surfaceType','surfaceTypeSource','traversalRole','renderKind','worldBounds'];
const renderKinds=['native_cube','native_primitive','ai_native_static_mesh','point_light','unknown'];
const boundsSources=['native_primitive_render_matrix','native_static_mesh_draw_inputs'];
const token=()=>randomBytes(16).toString('hex');
const plain=value=>value!==null&&typeof value==='object'&&!Array.isArray(value)&&Object.getPrototypeOf(value)===Object.prototype;
const identity=value=>typeof value==='string'&&/^[a-zA-Z0-9][a-zA-Z0-9_.:-]{0,127}$/.test(value);
const freeze=value=>{Object.freeze(value);for(const item of Object.values(value))if(item&&typeof item==='object')freeze(item);return value;};
const boundary=Object.freeze({productionContentMutated:false,productionSaveInvoked:false,actorPlaytestAuthorized:false,
  geometryMutated:false,renderedVerificationPending:true,fixtureCacheJournalCovered:false});
function argumentsFor(value,allowed,required=[]){
  if(!plain(value)||Object.keys(value).some(key=>!allowed.includes(key))||required.some(key=>!Object.hasOwn(value,key)))throw Error('editor_property_arguments_invalid');
}
function text(value,maxBytes){
  return typeof value==='string'&&value.length>0&&Buffer.byteLength(value,'utf8')<=maxBytes&&
    Buffer.from(value,'utf8').toString('utf8')===value&&!/[\u0000-\u001f\u007f-\u009f]/u.test(value);
}
function finite(value,min,max){return typeof value==='number'&&Number.isFinite(value)&&value>=min&&value<=max;}
const exactKeys=(value,keys)=>plain(value)&&Object.keys(value).length===keys.length&&keys.every(key=>Object.hasOwn(value,key));
function surfaceBounds(value){
  if(value?.status==='unavailable'){
    if(!exactKeys(value,['status','reason'])||typeof value.reason!=='string'||!/^[A-Za-z0-9_.:-]{1,96}$/.test(value.reason))
      throw Error('editor_surface_world_bounds_invalid');
    return;
  }
  if(!exactKeys(value,['status','min','max','source'])||value.status!=='available'||!boundsSources.includes(value.source)||
    [value.min,value.max].some(vector=>!Array.isArray(vector)||vector.length!==3||Array.from(vector).some(item=>typeof item!=='number'||!Number.isFinite(item)))||
    value.min.some((item,index)=>item>value.max[index]))throw Error('editor_surface_world_bounds_invalid');
}
function targetContext(value){
  if(!editorSurfaceTypes.includes(value.surfaceType)||!['native_traversal_and_plan_role','unknown'].includes(value.surfaceTypeSource)||
    (value.surfaceType==='unknown')!==(value.surfaceTypeSource==='unknown')||
    !['support','obstacle','none','unknown'].includes(value.traversalRole)||!renderKinds.includes(value.renderKind)||
    value.surfaceType==='walkable_support'&&value.traversalRole!=='support'||
    value.surfaceType==='structural_wall'&&value.traversalRole!=='obstacle'||
    value.surfaceType==='point_light'&&(value.renderKind!=='point_light'||value.traversalRole!=='none'))
    throw Error('editor_surface_target_context_invalid');
  surfaceBounds(value.worldBounds);
  if(value.worldBounds.status==='available'&&
    (value.worldBounds.source==='native_static_mesh_draw_inputs'?value.renderKind!=='ai_native_static_mesh':!['native_cube','native_primitive'].includes(value.renderKind)))
    throw Error('editor_surface_world_bounds_invalid');
  return Object.fromEntries(targetContextKeys.map(key=>[key,structuredClone(value[key])]));
}
export function validateEditorMaterialTargetType(expectedSurfaceType,observation){
  if(!editorSurfaceTypes.includes(expectedSurfaceType)||expectedSurfaceType==='unknown')throw Error('editor_material_surface_type_required');
  validateEditorMaterialObservation(observation);
  if(observation.surfaceType==='unknown')throw Error('editor_material_surface_type_unknown');
  if(expectedSurfaceType!==observation.surfaceType)throw Error('editor_material_surface_type_mismatch');
  return expectedSurfaceType;
}
// Only the private owned mailbox accepts native Session identity. The public
// projection has response-only surfaceRefs, never write observations/targets.
export function validateEditorSurfaceContext(value,{publicView=false}={}){
  if(!exactKeys(value,publicView?publicSurfaceContextKeys:surfaceContextKeys)||value.schema!=='ai.native.editor_surface_context.v1'||
    value.pixelAttribution!=='unknown'||value.renderedVisibility!=='unknown'||value.boundsOnly!==true||
    !Array.isArray(value.surfaces)||value.surfaces.length>64||!publicView&&(!identity(value.sessionId)||
      !Number.isSafeInteger(value.documentRevision)||value.documentRevision<0||typeof value.planSha256!=='string'||!/^[a-f0-9]{64}$/.test(value.planSha256)))
    throw Error('editor_surface_context_invalid');
  const refKey=publicView?'surfaceRef':'partId',keys=publicView?surfaceKeys.map(key=>key==='partId'?refKey:key):surfaceKeys;
  for(const item of value.surfaces){
    if(!exactKeys(item,keys)||!(publicView?typeof item.surfaceRef==='string'&&/^[a-f0-9]{32}$/.test(item.surfaceRef):text(item.partId,96))||
      typeof item.displayName!=='string'||Buffer.byteLength(item.displayName,'utf8')>1024||
      Buffer.from(item.displayName,'utf8').toString('utf8')!==item.displayName||/[\u0000-\u001f\u007f-\u009f]/u.test(item.displayName)||
      !renderKinds.includes(item.renderKind)||typeof item.semanticRole!=='string'||!/^[a-z][a-z0-9_]{0,95}$/.test(item.semanticRole)||
      !['native_resolved_plan_intent','unknown'].includes(item.semanticRoleSource)||
      (item.semanticRole==='unknown')!==(item.semanticRoleSource==='unknown')||typeof item.materialEditable!=='boolean'||
      item.materialEditable&&item.renderKind!=='native_cube'||item.pixelAttribution!=='unknown'||item.renderedVisibility!=='unknown')
      throw Error('editor_surface_observation_invalid');
    targetContext(item);
  }
  if(new Set(value.surfaces.map(item=>item[refKey])).size!==value.surfaces.length)throw Error('editor_surface_observations_invalid');
  return value;
}
export function validateEditorPropertyChanges(value,{complete=false}={}){
  argumentsFor(value,fields,complete?fields:[]);
  if(Object.keys(value).length===0)throw Error('editor_property_change_required');
  if(Object.hasOwn(value,'colorLinear')&&(!Array.isArray(value.colorLinear)||value.colorLinear.length!==3||
    value.colorLinear.some(item=>!finite(item,0,1))))throw Error('editor_property_color_invalid');
  if(Object.hasOwn(value,'radiusMeters')&&!finite(value.radiusMeters,.1,64))throw Error('editor_property_radius_invalid');
  if(Object.hasOwn(value,'intensityRelative')&&!finite(value.intensityRelative,0,10_000))throw Error('editor_property_intensity_invalid');
  for(const key of ['enabled','castShadows'])if(Object.hasOwn(value,key)&&typeof value[key]!=='boolean')throw Error('editor_property_boolean_invalid');
  return value;
}
export function validateEditorPropertyObservation(value){
  if(!plain(value)||!identity(value.sessionId)||!Number.isSafeInteger(value.documentRevision)||value.documentRevision<0||
    !text(value.partId,96)||!text(value.bindingIdentity,96))throw Error('editor_property_observation_invalid');
  const components=value.bindingIdentity.split(':');
  if(components.length!==4||components.some(item=>!/^(?:0|[1-9][0-9]{0,19})$/.test(item)||BigInt(item)>18446744073709551615n))
    throw Error('editor_property_observation_identity_invalid');
  validateEditorPropertyChanges(value.pointLight,{complete:true});
  return value;
}
export function validateEditorMaterialChanges(value,{complete=false}={}){
  argumentsFor(value,materialKeys,complete?materialKeys:[]);
  if(Object.keys(value).length===0)throw Error('editor_material_change_required');
  if(Object.hasOwn(value,'baseColorLinear')&&(!Array.isArray(value.baseColorLinear)||value.baseColorLinear.length!==3||
    Array.from(value.baseColorLinear).some(item=>!finite(item,0,1))))throw Error('editor_material_color_invalid');
  for(const key of ['roughness','metallic'])if(Object.hasOwn(value,key)&&!finite(value[key],0,1))throw Error('editor_material_scalar_invalid');
  return value;
}
export function validateEditorMaterialObservation(value){
  if(!plain(value)||Object.hasOwn(value,'pointLight')||!identity(value.sessionId)||!Number.isSafeInteger(value.documentRevision)||value.documentRevision<0||
    !text(value.partId,96)||!text(value.bindingIdentity,96))throw Error('editor_material_observation_invalid');
  const components=value.bindingIdentity.split(':');
  if(components.length!==4||components.some(item=>!/^(?:0|[1-9][0-9]{0,19})$/.test(item)||BigInt(item)>18446744073709551615n))
    throw Error('editor_material_observation_identity_invalid');
  validateEditorMaterialChanges(value.material,{complete:true});
  targetContext(value);
  if(value.renderKind!=='native_cube')throw Error('editor_material_observation_invalid');
  return value;
}
const metadata=value=>typeof value==='string'&&/^[A-Za-z0-9_.:-]{1,128}$/.test(value);
function nativePointLightProjection(value){
  // The native response contains read-only rendering diagnostics as well as
  // the public five parameters. Project only those parameters for comparison;
  // input and private observations retain their exact five-key schema.
  if(!plain(value)||fields.some(key=>!Object.hasOwn(value,key)))throw Error('editor_property_actual_readback_invalid');
  const projected=Object.fromEntries(fields.map(key=>[key,value[key]]));
  return validateEditorPropertyChanges(projected,{complete:true});
}
function nativeMaterialProjection(value){
  if(!plain(value)||materialKeys.some(key=>!Object.hasOwn(value,key)))throw Error('editor_material_actual_readback_invalid');
  return validateEditorMaterialChanges(Object.fromEntries(materialKeys.map(key=>[key,value[key]])),{complete:true});
}
function sameNativeProperty(a,b){
  // Native parameters are IEEE-754 float32. Single and nine-significant-digit
  // native JSON serializers may spell one stored value differently. Compare
  // that exact storage value, not an epsilon: adjacent float32 values differ.
  if(Array.isArray(a))return a.every((item,index)=>Math.fround(item)===Math.fround(b[index]));
  return typeof a==='number'?Math.fround(a)===Math.fround(b):a===b;
}
export function validateEditorPropertyReply(value,{operation,observation,changes,expectedSurfaceType}={}){
  if(value?.schema!=='ai.native.editor_property_reply.v1'||value.operation!==operation||
    !['completed','rejected'].includes(value.status)||value.transactionSettled!==true)throw Error('editor_property_request_unconfirmed');
  if(value.status==='rejected')return value;
  if(operation==='observe_surfaces'){
    validateEditorSurfaceContext(value.surfaceContext);
  }else if(operation==='list'||operation==='list_materials'){
    if(!Array.isArray(value.observations)||value.observations.length>64)throw Error('editor_property_reply_invalid');
    for(const item of value.observations)(operation==='list_materials'?validateEditorMaterialObservation:validateEditorPropertyObservation)(item);
    if(new Set(value.observations.map(item=>item.partId)).size!==value.observations.length||
      new Set(value.observations.map(item=>item.sessionId)).size>1||new Set(value.observations.map(item=>item.documentRevision)).size>1)
      throw Error('editor_property_observations_invalid');
  }else if(operation==='set'||operation==='set_material'){
    const material=operation==='set_material',actual=(material?validateEditorMaterialObservation:validateEditorPropertyObservation)(value.observation),
      result=value.result,evidence=value.changesEvidence;
    if(!observation||actual.sessionId!==observation.sessionId||actual.partId!==observation.partId||actual.bindingIdentity!==observation.bindingIdentity||
      typeof result?.changed!=='boolean'||!Number.isSafeInteger(observation.documentRevision+(result.changed?1:0))||
      actual.documentRevision!==observation.documentRevision+(result.changed?1:0)||result.patchSameEntity!==true||
      result.productionContentMutated!==false||result.productionSaveInvoked!==false||result.geometryMutated!==false||
      result.renderedVerificationPending!==true||evidence?.verified!==true||!metadata(evidence.requestId)||!metadata(evidence.correlationId)||
      !Number.isSafeInteger(evidence.recordCount)||evidence.recordCount<0||evidence.recordCount>1024||
      !Array.isArray(evidence.fieldNames)||evidence.fieldNames.length>7||evidence.fieldNames.some(name=>typeof name!=='string'||!/^[A-Za-z][A-Za-z0-9_.]{0,95}$/.test(name)))
      throw Error('editor_property_completed_evidence_invalid');
    if(material){
      if(result.fixtureCacheJournalCovered!==false||evidence.fieldNames.length>5||
        evidence.fieldNames.some(name=>!materialJournalFields.includes(name))||new Set(evidence.fieldNames).size!==evidence.fieldNames.length||
        evidence.recordCount!==evidence.fieldNames.length||
        (result.changed?(evidence.recordCount===0||evidence.fieldNames.length===0):(evidence.recordCount!==0||evidence.fieldNames.length!==0)))
        throw Error('editor_material_completed_evidence_invalid');
      validateEditorMaterialObservation(observation);
      validateEditorMaterialTargetType(expectedSurfaceType,actual);
      if(JSON.stringify(targetContext(actual))!==JSON.stringify(targetContext(observation)))throw Error('editor_material_target_context_changed');
      const parameters=nativeMaterialProjection(result.actualMaterial);
      for(const key of materialKeys)if(!sameNativeProperty(actual.material[key],parameters[key]))throw Error('editor_material_actual_readback_mismatch');
      if(changes!==undefined){
        validateEditorMaterialChanges(changes);const expected={...observation.material,...changes};
        for(const key of materialKeys)if(!sameNativeProperty(actual.material[key],expected[key]))throw Error('editor_material_actual_readback_mismatch');
      }
      const changedFields=materialJournalFields.filter((field,index)=>index<3?
        !sameNativeProperty(actual.material.baseColorLinear[index],observation.material.baseColorLinear[index]):
        !sameNativeProperty(actual.material[field],observation.material[field]));
      if((changedFields.length>0)!==result.changed||changedFields.length!==evidence.fieldNames.length||
        evidence.fieldNames.some(field=>!changedFields.includes(field)))throw Error('editor_material_completed_evidence_invalid');
    }else{
      const parameters=nativePointLightProjection(result.actualPointLight);
      for(const key of fields)if(!sameNativeProperty(actual.pointLight[key],parameters[key]))throw Error('editor_property_actual_readback_mismatch');
    }
  }else throw Error('editor_property_arguments_invalid');
  return value;
}
function label(value,fallback='Point light'){return typeof value==='string'?value.replace(/[\u0000-\u001f\u007f-\u009f]/gu,'')
  .replace(/(?:[A-Za-z]:[\\/]|\\\\)[^\s"'<>]*/g,'[本地路径]').slice(0,160):fallback;}
function surfaceLabel(value){return label(value,'Surface').replace(/(?:^|\s)\/(?:[^\s"'<>]+\/)[^\s"'<>]*/g,' [本地路径]')
  .replace(/[\uD800-\uDBFF]$/u,'');}
function safeFailure(reply){
  const code=reply.failure?.code;
  return typeof code==='string'&&/^[a-z][a-z0-9_]{0,127}$/.test(code)?code:'editor_property_rejected';
}
export const isEditorPropertyClient=client=>installed.has(client);
export const isEditorPropertyFixtureClient=client=>fixtures.has(client);

function createClient({taskService},fixture){
  if(fixture?(!taskService||taskService.executionMode!=='offline_fixture'||typeof taskService.requestEditorProperty!=='function'||typeof taskService.stop!=='function'):
    !isMapTaskService(taskService))throw Error('editor_property_trusted_task_required');
  if(taskService.supportsEditorProperties!==true)throw Error('editor_property_not_installed');
  if(typeof taskService.projectRoot!=='string'||!isAbsolute(taskService.projectRoot)||typeof taskService.deploymentBinding!=='string'||!taskService.deploymentBinding)
    throw Error('editor_property_project_binding_required');
  if(!fixture&&taskService.executionMode!=='native_visible')throw Error('editor_property_live_task_required');
  // Production services are branded and installation-owned. They publish true
  // only after the optional editor-property1.1 material contract is certified.
  // Capture once: mutating caller/model JSON cannot strengthen this client.
  const supportsEditorMaterials=taskService.supportsEditorMaterials===true;
  const supportsEditorSurfaceObservations=taskService.supportsEditorSurfaceObservations===true;
  const targets=new Map(),sessions=new Set(),sealed=new Set(),epochs=new Map();let closing=false,closeWork=null;
  const invalidateSession=sessionId=>{if(!identity(sessionId))throw Error('editor_property_session_invalid');
    epochs.set(sessionId,(epochs.get(sessionId)??0)+1);
    for(const [key,target]of targets)if(target.sessionId===sessionId)targets.delete(key);};
  function execution(context){
    if(!context||!identity(context.sessionId)||!(context.signal instanceof AbortSignal))throw Error('editor_property_execution_context_required');
    context.signal.throwIfAborted();
    if(closing||sealed.has(context.sessionId))throw Error('editor_property_scope_closing');
    if(!sessions.has(context.sessionId)&&sessions.size>=maxSessions)throw Error('editor_property_session_budget_exceeded');
    sessions.add(context.sessionId);return context.sessionId;
  }
  function publicResult(value,extra={},material=false){return {schema:material?'ai.native.editor_material_feedback.v1':'ai.native.editor_point_light_feedback.v1',status:value.status,
    ...(value.status==='rejected'?{errorCode:safeFailure(value)}:{}),executionMode:fixture?'offline_fixture':'native_visible',
    ...(fixture?{fixtureOnly:true}:{}),...extra,...boundary,...(material?{derivedLightingVerificationPending:true}:{})};}
  async function listTargets(input,context,material=false){
    if(material&&!supportsEditorMaterials)throw Error('editor_material_not_installed');
    argumentsFor(input,[]);const sessionId=execution(context);invalidateSession(sessionId);const epoch=epochs.get(sessionId);
    const operation=material?'list_materials':'list',validateObservation=material?validateEditorMaterialObservation:validateEditorPropertyObservation;
    const value=validateEditorPropertyReply(await taskService.requestEditorProperty({operation},{signal:context.signal}),{operation});
    const collection=material?'materials':'lights',property=material?'material':'pointLight';
    if(value.status==='rejected')return publicResult(value,{[collection]:[]},material);
    const observations=value.observations.map(item=>structuredClone(validateObservation(item)));
    if(typeof value.previewJobId!=='string'||!/^[a-f0-9]{32}$/.test(value.previewJobId))throw Error('editor_property_preview_binding_invalid');
    if(closing||sealed.has(sessionId)||context.signal.aborted||epochs.get(sessionId)!==epoch){invalidateSession(sessionId);throw Error('editor_property_dispatch_sealed');}
    for(const [key,target]of targets)if(target.expiresAt<=Date.now())targets.delete(key);
    if(targets.size+observations.length>maxTargets)throw Error('editor_property_target_budget_exceeded');
    const listed=observations.map(observation=>{
      const targetRef=token();targets.set(targetRef,{sessionId,property,expiresAt:Date.now()+lifetimeMs,observation,previewJobId:value.previewJobId});
      return {targetRef,displayName:label(observation.displayName,material?'Material':'Point light'),[property]:structuredClone(observation[property]),
        ...(material?targetContext(observation):{})};
    });
    return publicResult(value,{[collection]:listed,expiresAfterMs:lifetimeMs},material);
  }
  async function setTarget(input,context,material=false){
    if(material&&!supportsEditorMaterials)throw Error('editor_material_not_installed');
    argumentsFor(input,['targetRef',...(material?['expectedSurfaceType',...materialKeys]:fields)],material?['targetRef','expectedSurfaceType']:['targetRef']);const sessionId=execution(context);
    const {targetRef,expectedSurfaceType,...changes}=input;(material?validateEditorMaterialChanges:validateEditorPropertyChanges)(changes);
    const target=targets.get(targetRef),property=material?'material':'pointLight';
    if(typeof targetRef!=='string'||!/^[a-f0-9]{32}$/.test(targetRef)||!target||target.sessionId!==sessionId||target.property!==property)
      throw Error('editor_property_target_not_owned');
    if(target.expiresAt<=Date.now()){invalidateSession(sessionId);throw Error('editor_property_target_expired');}
    if(material)validateEditorMaterialTargetType(expectedSurfaceType,target.observation);
    // Both domains share the Editor revision. Consume all scope observations
    // before dispatch; rejected/unknown writes never heal or replay themselves.
    invalidateSession(sessionId);
    const operation=material?'set_material':'set',value=validateEditorPropertyReply(await taskService.requestEditorProperty({operation,
      observation:structuredClone(target.observation),changes:structuredClone(changes),...(material?{expectedSurfaceType}:{})},
      {signal:context.signal,expectedPreviewJobId:target.previewJobId}),{operation,observation:target.observation,...(material?{changes,expectedSurfaceType}:{})});
    if(value.status==='rejected')return publicResult(value,{},material);
    const actual=(material?validateEditorMaterialObservation:validateEditorPropertyObservation)(value.observation);
    if(actual.sessionId!==target.observation.sessionId||actual.partId!==target.observation.partId)throw Error('editor_property_actual_target_mismatch');
    return publicResult(value,{[material?'actualMaterial':'actualPointLight']:structuredClone(actual[property]),changed:value.result?.changed===true,
      ...(material?{surfaceType:actual.surfaceType}:{}),
      traceEvidence:{available:true,verified:true,requestId:value.changesEvidence.requestId,correlationId:value.changesEvidence.correlationId,
        fieldNames:[...value.changesEvidence.fieldNames],recordCount:value.changesEvidence.recordCount}},material);
  }
  async function observeSurfaces(input,context){
    if(!supportsEditorSurfaceObservations)throw Error('editor_surface_observation_not_installed');
    argumentsFor(input,[]);const sessionId=execution(context);invalidateSession(sessionId);const epoch=epochs.get(sessionId);
    const operation='observe_surfaces',value=validateEditorPropertyReply(await taskService.requestEditorProperty({operation},{signal:context.signal}),{operation});
    if(closing||sealed.has(sessionId)||context.signal.aborted||epochs.get(sessionId)!==epoch){invalidateSession(sessionId);throw Error('editor_property_dispatch_sealed');}
    if(typeof value.previewJobId!=='string'||!/^[a-f0-9]{32}$/.test(value.previewJobId))throw Error('editor_property_preview_binding_invalid');
    const surfaceContext=validateEditorSurfaceContext({schema:'ai.native.editor_surface_context.v1',
      surfaces:value.status==='rejected'?[]:value.surfaceContext.surfaces.map(item=>({surfaceRef:token(),displayName:surfaceLabel(item.displayName),
        renderKind:item.renderKind,semanticRole:item.semanticRole,semanticRoleSource:item.semanticRoleSource,materialEditable:item.materialEditable,
        surfaceType:item.surfaceType,surfaceTypeSource:item.surfaceTypeSource,traversalRole:item.traversalRole,
        worldBounds:structuredClone(item.worldBounds),pixelAttribution:'unknown',renderedVisibility:'unknown'})),
      pixelAttribution:'unknown',renderedVisibility:'unknown',boundsOnly:true},{publicView:true});
    return {schema:'ai.native.editor_surface_feedback.v1',status:value.status,...(value.status==='rejected'?{errorCode:safeFailure(value)}:{}),
      executionMode:fixture?'offline_fixture':'native_visible',...(fixture?{fixtureOnly:true}:{}),readonly:true,surfaceContext,...boundary};
  }
  const api={projectRoot:taskService.projectRoot,executionMode:fixture?'offline_fixture':'native_visible',
    supportsEditorMaterials,supportsEditorSurfaceObservations,
    deploymentBinding:createHash('sha256').update(JSON.stringify({taskBinding:taskService.deploymentBinding,
      policy:supportsEditorMaterials?'observed-owned-point-light-typed-material-v2':'observed-owned-point-light-v1',lifetimeMs,
      executionMode:fixture?'offline_fixture':'native_visible',...(supportsEditorSurfaceObservations?{surfaceObservations:'native-bounds-plan-intent-typed-readonly-v2'}:{})})).digest('hex'),
    list:(input,context)=>listTargets(input,context),
    set:(input,context)=>setTarget(input,context),
    listMaterials:(input,context)=>listTargets(input,context,true),
    setMaterial:(input,context)=>setTarget(input,context,true),
    observeSurfaces,
    invalidateSession,
    async cancelSession(sessionId){invalidateSession(sessionId);return taskService.stop({});},
    async closeSession(sessionId){invalidateSession(sessionId);sealed.add(sessionId);return taskService.stop({});},
    close(){if(closeWork)return closeWork;closing=true;targets.clear();
      closeWork=Promise.resolve().then(()=>taskService.stop({})).catch(error=>{closeWork=null;throw error;});return closeWork;},
  };
  freeze(api);(fixture?fixtures:installed).add(api);return api;
}
export const createEditorPropertyClient=options=>createClient(options??{},false);
// Test-only, explicitly separate from production installation authority.
export const createEditorPropertyFixtureClient=options=>createClient(options??{},true);
