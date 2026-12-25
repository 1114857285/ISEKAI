// Ordinary deterministic map tasks over a private stdio connection. No model,
// API key, fixture Provider, arbitrary modules, or protocol-selected paths.
import {fileURLToPath} from 'node:url';
import {resolve,join,isAbsolute,dirname,basename} from 'node:path';
import {lstat,open} from 'node:fs/promises';
import {createHash} from 'node:crypto';
import {createMapProductAdapter} from './lib/map-product-adapter.mjs';
import {createMapTaskService,dispatchMapTask} from './lib/map-task-service.mjs';
import {serve} from './lib/protocol.mjs';
import {safeLocalPath} from '../RoomSketch/author-update.mjs';

const hostPath=fileURLToPath(import.meta.url);
export async function resolveMapTaskPanelJob(packageRoot){
  // Only publisher-owned layouts. An installed copy must match this
  // project's active package, never fall back to another checkout or version.
  const installedHost=resolve(packageRoot,'tools/AgentHarness/map-task-host.mjs');
  const componentHost=resolve(packageRoot,'components/agent-runtime/tools/AgentHarness/map-task-host.mjs');
  if([installedHost,componentHost].some(path=>resolve(hostPath).toLowerCase()===path.toLowerCase())){
    return {layout:'installed',path:await file(join(packageRoot,'tools/Start-AiNativePanelJob.ps1'),'installed_controlled_panel_job')};
  }
  const harnessDirectory=dirname(hostPath),toolsDirectory=dirname(harnessDirectory),sourceRoot=dirname(toolsDirectory);
  if(basename(harnessDirectory)!=='AgentHarness'||basename(toolsDirectory)!=='Tools')throw Error('map_task_host_layout_unsupported');
  let source;
  try{source=await json(join(sourceRoot,'AiNative/Distribution/AiNativeSdk/ainative-sdk.source.json'),'publisher_source_descriptor');}
  catch(error){if(error.code==='ENOENT')throw Error('map_task_installed_host_binding_mismatch');throw error;}
  if(source.schema!=='ai.native.sdk.source.v1')throw Error('map_task_source_layout_invalid');
  return {layout:'source',path:await file(fileURLToPath(new URL('../AiNativeSdk/Start-AiNativePanelJob.ps1',import.meta.url)),'publisher_controlled_panel_job')};
}
export function parseMapTaskLaunchOptions(args){
  if(args.length===1&&args[0]==='--help')return {mode:'help'};
  const values={};let check=false;
  for(let index=0;index<args.length;index++){
    const key=args[index];
    if(key==='--check-installation'){if(check)throw Error('map_task_launch_options_invalid');check=true;continue;}
    if(!['--project-root','--catalog','--importer','--powershell'].includes(key)||Object.hasOwn(values,key))throw Error('map_task_launch_options_invalid');
    const value=args[++index];if(typeof value!=='string'||!value.trim()||value.startsWith('--')||value.length>4096)throw Error('map_task_launch_options_invalid');values[key]=value;
  }
  if(!values['--project-root']||!values['--catalog'])throw Error('map_task_explicit_project_and_catalog_required');
  return {mode:check?'check':'serve',projectRoot:resolve(values['--project-root']),catalogPath:values['--catalog'],
    ...(values['--importer']?{importerPath:values['--importer']}:{}),powershellPath:values['--powershell']??'pwsh.exe'};
}
async function file(path,name){
  const full=resolve(path);
  for(let item=full;;item=dirname(item)){
    const info=await lstat(item);if(info.isSymbolicLink())throw Error('map_task_installation_reparse_rejected');
    if(item===full&&!info.isFile())throw Error('map_task_installation_'+name+'_file_required');if(dirname(item)===item)break;
  }
  return full;
}
async function json(path,name,maxBytes=2_000_000){
  await file(path,name);const handle=await open(path,'r');
  try{const bytes=Buffer.alloc(maxBytes+1);let count=0;
    while(count<bytes.length){const {bytesRead}=await handle.read(bytes,count,bytes.length-count,count);if(!bytesRead)break;count+=bytesRead;}
    if(count>maxBytes)throw Error('map_task_installation_'+name+'_budget_exceeded');
    try{return JSON.parse(bytes.subarray(0,count).toString('utf8').replace(/^\uFEFF/,''));}catch{throw Error('map_task_installation_'+name+'_json_invalid');}
  }finally{await handle.close();}
}
// Optional component, not a CLI/model flag. Old packages keep their existing
// preview lane. Once present, corrupt/mismatched pins fail rather than silently
// dropping an installed editing capability.
export async function inspectEditorPropertyBinding({packageRoot,lock,panelJobPath}){
  const modulePath=join(packageRoot,'tools/AiNativeEditorProperty.psm1');
  try{await lstat(modulePath);}catch(error){if(error.code==='ENOENT')return {available:false};throw error;}
  const manifest=await json(join(packageRoot,'manifest.json'),'editor_property_manifest');
  if(manifest.schema!=='ai.native.sdk.package_manifest.v1'||manifest.version!==lock.version||
    manifest.packageContentSha256!==lock.packageContentSha256||manifest.contentIdentityOrder!=='ordinal-v1'||
    !Array.isArray(manifest.files)||manifest.fileCount!==manifest.files.length)throw Error('editor_property_installation_manifest_invalid');
  const pins=new Map();
  for(const item of manifest.files){
    if(!item||typeof item.path!=='string'||!item.path||item.path.includes('\\')||isAbsolute(item.path)||
      item.path.split('/').some(value=>!value||value==='.'||value==='..')||
      !/^[a-f0-9]{64}$/.test(item.sha256)||!Number.isSafeInteger(item.bytes)||item.bytes<0||pins.has(item.path))
      throw Error('editor_property_installation_manifest_invalid');
    pins.set(item.path,item);
  }
  const identity=[...pins.keys()].sort().map(path=>path+'='+pins.get(path).sha256).join('\n');
  if(createHash('sha256').update(identity).digest('hex')!==manifest.packageContentSha256)throw Error('editor_property_installation_manifest_identity_mismatch');
  async function verify(path,actualPath=join(packageRoot,path)){
    const pin=pins.get(path);if(!pin||pin.bytes>2_000_000)throw Error('editor_property_installation_pin_missing');
    await file(actualPath,'editor_property_bound_file');const handle=await open(actualPath,'r');
    try{const bytes=Buffer.alloc(pin.bytes+1);let count=0;
      while(count<bytes.length){const read=await handle.read(bytes,count,bytes.length-count,count);if(!read.bytesRead)break;count+=read.bytesRead;}
      if(count!==pin.bytes||createHash('sha256').update(bytes.subarray(0,count)).digest('hex')!==pin.sha256)throw Error('editor_property_installation_file_mismatch');
    }finally{await handle.close();}
  }
  await verify('tools/AiNativeEditorProperty.psm1');
  await verify('tools/Start-AiNativePanelJob.ps1',panelJobPath);
  await verify('contracts/editor-property.v1.json');
  const contract=await json(join(packageRoot,'contracts/editor-property.v1.json'),'editor_property_contract',65_536);
  const material=contract.version==='1.1.0';
  const methods=material?['setPointLight','setMaterial']:['setPointLight'];
  if(contract.schema!=='ai.native.editor_property_component.v1'||contract.componentId!=='ai.native.editor-property'||
    !['1.0.0','1.1.0'].includes(contract.version)||contract.capabilityId!=='editor.property.session'||contract.capabilityVersion!==contract.version||
    !Array.isArray(contract.methods)||contract.methods.length!==methods.length||methods.some((name,index)=>contract.methods[index]!==name)||contract.nativeBindingRequired!==true)
    throw Error('editor_property_installation_contract_mismatch');
  const surfaces=contract.supportsSurfaceObservation===true;
  if(surfaces&&(contract.surfaceObservation?.version!=='1.0.0'||contract.surfaceObservation?.operation!=='observe_surfaces'||
    contract.surfaceObservation?.nativeCapabilityId!=='session.editor.draft'||contract.surfaceObservation?.nativeCapabilityVersion!=='1.6.0'||
    contract.surfaceObservation?.nativeMethod!=='inspectSessionDraft'||contract.surfaceObservation?.accessClass!=='ReadOnly'||
    contract.surfaceObservation?.boundsOnly!==true||contract.surfaceObservation?.pixelAttribution!=='unknown'||
    contract.surfaceObservation?.renderedVisibility!=='unknown'))throw Error('editor_surface_installation_contract_mismatch');
  return {available:true,materialsAvailable:material,surfaceObservationsAvailable:surfaces,capabilityId:contract.capabilityId,capabilityVersion:contract.capabilityVersion,
    packageContentSha256:manifest.packageContentSha256,moduleSha256:pins.get('tools/AiNativeEditorProperty.psm1').sha256,
    nativeBindingVerified:false};
}
export async function inspectMapTaskInstallation(options){
  const root=resolve(options.projectRoot),rootInfo=await lstat(root);
  if(!rootInfo.isDirectory()||rootInfo.isSymbolicLink())throw Error('map_task_installation_project_directory_required');
  const lockPath=await safeLocalPath(root,'ThirdParty/AiNativeSdk/ainative-sdk.lock.json'),lock=await json(lockPath,'sdk_lock',131_072);
  if(lock.schema!=='ai.native.sdk.consumer_lock.v1'||typeof lock.packagePath!=='string'||isAbsolute(lock.packagePath)||
    typeof lock.version!=='string')throw Error('map_task_installation_sdk_lock_invalid');
  const packageRoot=await safeLocalPath(root,lock.packagePath),packageInfo=await lstat(packageRoot);
  if(!packageInfo.isDirectory()||packageInfo.isSymbolicLink())throw Error('map_task_installation_package_directory_required');
  const importerPath=await file(await safeLocalPath(root,options.importerPath??join(packageRoot,'tools/Import-AiNativeRoomSketch.ps1')),'importer');
  const panelPath=await file(await safeLocalPath(root,join(packageRoot,'tools/Start-AiNativePlayPanel.ps1')),'manual_panel');
  const runner=await resolveMapTaskPanelJob(packageRoot),panelJobPath=runner.path;
  const editorProperty=await inspectEditorPropertyBinding({packageRoot,lock,panelJobPath});
  const catalogPath=await safeLocalPath(root,options.catalogPath),catalog=await json(catalogPath,'catalog');
  if(catalog.schema!=='ai.native.manual_play_catalog.v1'||!Array.isArray(catalog.maps))throw Error('map_task_installation_catalog_invalid');
  // A maps=[] catalog is a legitimate first-map destination. Required project
  // bindings below remain mandatory; no bootstrap/example map is inserted.
  const bindings={};
  for(const [name,value] of Object.entries({executable:catalog.executable,workerBinding:catalog.workerBinding,adapterBinding:catalog.adapterBinding,
    constructionLauncher:catalog.sketchImport?.constructionLauncher,constructionStopper:catalog.sketchImport?.constructionStopper})){
    if(typeof value!=='string'||!value||isAbsolute(value))throw Error('map_task_installation_'+name+'_binding_required');
    bindings[name]=await file(await safeLocalPath(root,value),name);
  }
  const report={schema:'ai.native.map_task_installation.v1',status:'map_task_lane_ready',sdkVersion:lock.version,
    productActivationStatus:lock.productActivationStatus??'unknown',wholeProductInstallationVerified:false,
    requiredLaneBindingsVerified:true,editorProperty,mapCount:catalog.maps.length,hostLayout:runner.layout,generationLlmCalls:0,apiCalled:false,nativeStarted:false,
    actorPlaytestAuthorized:false,productionSceneModified:false,
    message:'当前地图任务入口所需绑定已找到；不是完整 SDK/Stable/Runtime 激活验收。'};
  const config={authorUpdate:{projectRoot:root,catalogPath,importerPath,panelPath,powershellPath:options.powershellPath},
    nativePreview:{projectRoot:root,catalogPath,panelJobPath,controlDirectoryRoot:join(root,'.codex-work/agent-map-tasks/native'),
      enableEditorProperties:editorProperty.available,enableEditorMaterials:editorProperty.materialsAvailable===true,
      enableEditorSurfaceObservations:editorProperty.surfaceObservationsAvailable===true,powershellPath:options.powershellPath}};
  return {report,config};
}
export async function main(args=process.argv.slice(2),{input=process.stdin,output=process.stdout}={}){
  const options=parseMapTaskLaunchOptions(args);
  if(options.mode==='help'){
    output.write('AI Native map tasks (deterministic, no LLM/API)\nnode map-task-host.mjs --project-root ROOT --catalog FILE [--importer FILE] [--powershell FILE]\nAdd --check-installation to inspect only; it never starts a game.\nPrivate NDJSON JSON-RPC: task.prepare/status/preview/stop/manual and shutdown.\n');return;
  }
  const installation=await inspectMapTaskInstallation(options);
  if(options.mode==='check'){output.write(JSON.stringify(installation.report)+'\n');return;}
  const adapter=createMapProductAdapter(installation.config),service=createMapTaskService({adapter});
  // Document JSON is capped at 2 MB by the adapter; allow the protocol envelope
  // without reducing the existing shared line/backpressure safety mechanism.
  await serve(service,{input,output,requestDispatch:dispatchMapTask,maxLineBytes:2_100_000,maxResponseBytes:1_048_576});
}
if(process.argv[1]&&fileURLToPath(import.meta.url)===resolve(process.argv[1])){
  main().catch(error=>{process.stderr.write('AI Native map task host stopped: '+error.message+'\n');process.exitCode=1;});
}
