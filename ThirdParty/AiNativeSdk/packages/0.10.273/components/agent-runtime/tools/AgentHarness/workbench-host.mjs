// Fixed, private GUI transport. No command/plugin/provider overrides in CLI.
import {resolve,join,dirname,isAbsolute} from 'node:path';
import {lstat,open} from 'node:fs/promises';
import {fileURLToPath} from 'node:url';
import {parseMapTaskLaunchOptions,inspectMapTaskInstallation} from './map-task-host.mjs';
import {createMapProductAdapter} from './lib/map-product-adapter.mjs';
import {createWorkbenchService,dispatchWorkbench} from './lib/workbench-service.mjs';
import {serve} from './lib/protocol.mjs';
import {safeLocalPath} from '../RoomSketch/author-update.mjs';

// A map catalog is a plugin binding, not a prerequisite for text conversations.
// Keep the legacy map launch parser's strict option/override rejection.
export function parseWorkbenchLaunchOptions(args){
  if(args.length===1&&args[0]==='--help')return {mode:'help'};
  return parseMapTaskLaunchOptions(args.includes('--catalog')?args:[...args,'--catalog','Tools/AiNativeSdk/manual-play.catalog.json']);
}
async function inspectWorkspaceCore(projectRoot){
  const root=resolve(projectRoot);
  for(let item=root;;item=dirname(item)){
    const info=await lstat(item);
    if(info.isSymbolicLink()||!info.isDirectory())throw Error('workspace_project_directory_invalid');
    if(dirname(item)===item)break;
  }
  const path=await safeLocalPath(root,'ThirdParty/AiNativeSdk/ainative-sdk.lock.json');
  const info=await lstat(path);if(!info.isFile())throw Error('workspace_sdk_lock_invalid');
  const handle=await open(path,'r');let lock;
  try{
    const bytes=Buffer.alloc(131_073);let count=0;
    while(count<bytes.length){const {bytesRead}=await handle.read(bytes,count,bytes.length-count,count);if(!bytesRead)break;count+=bytesRead;}
    if(count>131_072)throw Error('workspace_sdk_lock_budget_exceeded');
    try{lock=JSON.parse(bytes.subarray(0,count).toString('utf8').replace(/^\uFEFF/,''));}catch{throw Error('workspace_sdk_lock_invalid');}
  }finally{await handle.close();}
  if(lock?.schema!=='ai.native.sdk.consumer_lock.v1'||typeof lock.version!=='string'||!lock.version||
    typeof lock.packagePath!=='string'||!lock.packagePath||isAbsolute(lock.packagePath))throw Error('workspace_sdk_lock_invalid');
  const packageRoot=await safeLocalPath(root,lock.packagePath),packageInfo=await lstat(packageRoot);
  if(!packageInfo.isDirectory()||packageInfo.isSymbolicLink())throw Error('workspace_sdk_package_invalid');
  return {projectRoot:root,lock};
}
export async function inspectWorkbenchInstallation(options){
  // Invalid core installation and unsafe root remain fatal. Only an optional
  // map lane failure is isolated, with no placeholder map or guessed binding.
  const core=await inspectWorkspaceCore(options.projectRoot);
  try{
    const installation=await inspectMapTaskInstallation(options);
    return {...installation,projectRoot:core.projectRoot,mapLane:{available:true,errorCode:null}};
  }catch(error){
    const raw=error?.message;
    const code=error?.code==='ENOENT'?'workspace_map_binding_missing':
      typeof raw==='string'&&/^[a-z][a-z0-9_]{1,127}$/.test(raw)?raw:'workspace_map_lane_invalid';
    return {projectRoot:core.projectRoot,config:null,mapLane:{available:false,errorCode:code},
      report:{schema:'ai.native.workspace_installation.v1',status:'workspace_ready_map_unavailable',sdkVersion:core.lock.version,
        mapLaneAvailable:false,errorCode:code,wholeProductInstallationVerified:false,apiCalled:false,nativeStarted:false,
        actorPlaytestAuthorized:false,productionSceneModified:false,
        message:'通用与玩法设计对话可用；地图插件绑定不完整，未启用地图生成或原生执行。'}};
  }
}
export async function main(args=process.argv.slice(2),{input=process.stdin,output=process.stdout}={}){
  const options=parseWorkbenchLaunchOptions(args);
  if(options.mode==='help'){
    output.write('AI Native Agent workspace: general conversation and installed capability domains\nnode workbench-host.mjs --project-root ROOT [--catalog FILE] [--importer FILE] [--powershell FILE]\n--check-installation inspects only; no Agent API or native process is started.\nPrivate NDJSON includes workspace.capabilities, agent.selectDomain and existing bounded task/session methods.\n');return;
  }
  const installation=await inspectWorkbenchInstallation(options);
  if(options.mode==='check'){output.write(JSON.stringify(installation.report)+'\n');return;}
  const adapter=installation.config?createMapProductAdapter(installation.config):undefined;
  const service=createWorkbenchService({adapter,projectRoot:installation.projectRoot,
    ...(installation.mapLane.available?{}:{mapLaneError:installation.mapLane.errorCode})});
  await serve(service,{input,output,requestDispatch:dispatchWorkbench,maxLineBytes:2_100_000,maxResponseBytes:1_048_576});
}
if(process.argv[1]&&fileURLToPath(import.meta.url)===resolve(process.argv[1])){
  main().catch(error=>{process.stderr.write('AI Native WorkBench stopped: '+error.message+'\n');process.exitCode=1;});
}
