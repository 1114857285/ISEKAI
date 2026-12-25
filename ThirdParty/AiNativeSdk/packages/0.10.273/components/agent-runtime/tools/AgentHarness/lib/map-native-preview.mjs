// Trusted, project-bound construction-preview lane. This is not a Native shell
// or a replacement for the shared publisher PanelJob/SDK construction APIs.
import {randomBytes,createHash} from 'node:crypto';
import {spawn} from 'node:child_process';
import {open,readFile,writeFile,mkdir,lstat,rename,unlink} from 'node:fs/promises';
import {readFileSync,lstatSync} from 'node:fs';
import {resolve,join,isAbsolute,dirname} from 'node:path';
import {safeLocalPath} from '../../RoomSketch/author-update.mjs';
import {validateEditorPropertyObservation,validateEditorPropertyChanges,validateEditorPropertyReply,validateEditorMaterialObservation,validateEditorMaterialChanges,validateEditorMaterialTargetType} from './editor-property-client.mjs';

const installed=new WeakSet(),fixtures=new WeakSet();
const preparationTimeoutMs=5_000;
const token=()=>randomBytes(16).toString('hex');
const opaque=value=>typeof value==='string'&&/^[a-f0-9]{32}$/.test(value);
const sessionIdentity=value=>typeof value==='string'&&/^[a-zA-Z0-9][a-zA-Z0-9_.:-]{0,127}$/.test(value);
const sha=value=>createHash('sha256').update(value).digest('hex');
const samePath=(a,b)=>process.platform==='win32'?resolve(a).toLowerCase()===resolve(b).toLowerCase():resolve(a)===resolve(b);
const freeze=value=>{Object.freeze(value);for(const v of Object.values(value))if(v&&typeof v==='object')freeze(v);return value;};
const boundary=Object.freeze({runtimeVerified:false,actorPlaytestAuthorized:false,
  productionSceneModified:false,humanAcceptanceVerified:false,automaticMovementIssued:false});
const messages={preparing:'正在核对本会话生成结果与独立可见构造入口。',constructing:'独立可见宿主正在构造；尚未通过地图或玩法验收。',
  ready:'独立构造画面已就绪；你可以观察，未自动操作角色。',stopping:'正在停止后续派发，等待原生清理与所属进程退出。',
  stopped:'所属构造进程已停止，原生 Session 与历史残留已核对。',cancelled:'构造预览已协作停止；没有将取消等待冒充原生取消。',
  failed:'构造预览失败；请查看具体阶段原因。',unresolved:'停止或原生清理未确认，保留作业所有权，不能自动重做。'};
const terminal=new Set(['stopped','cancelled','failed','unresolved']);
function assertArguments(value,allowed,required){
  if(!value||typeof value!=='object'||Array.isArray(value)||Object.keys(value).some(k=>!allowed.includes(k))||required.some(k=>!Object.hasOwn(value,k)))throw Error('map_native_preview_arguments_invalid');
}
function number(value,name,min,max){if(!Number.isSafeInteger(value)||value<min||value>max)throw Error(name+'_invalid');return value;}
function cleanDetail(value){return typeof value==='string'?value.replace(/(?:[A-Za-z]:[\\/]|\\\\)[^\s"'<>]*/g,'[本地路径]')
  .replace(/(?:^|\s)\/(?:[^\s"'<>]+\/)[^\s"'<>]*/g,' [本地路径]').slice(0,1200):null;}
async function readJson(path,maxBytes=2_000_000){
  const stat=await lstat(path);if(!stat.isFile()||stat.isSymbolicLink())throw Error('map_native_preview_receipt_file_invalid');
  const handle=await open(path,'r');
  try{
    // Read at most budget + 1, even if the file grows after the stat.
    const bytes=Buffer.alloc(maxBytes+1);let count=0;
    while(count<bytes.length){const {bytesRead}=await handle.read(bytes,count,bytes.length-count,count);if(!bytesRead)break;count+=bytesRead;}
    if(count>maxBytes)throw Error('map_native_preview_receipt_budget_exceeded');
    return JSON.parse(bytes.subarray(0,count).toString('utf8').replace(/^\uFEFF/,''));
  }finally{await handle.close();}
}
async function boundedReadOnly(work,{signal,errorCode}={}){
  signal?.throwIfAborted();let timer,onAbort;
  const stopped=new Promise((_,reject)=>{
    timer=setTimeout(()=>reject(Error(errorCode)),preparationTimeoutMs);
    onAbort=()=>reject(signal.reason??new DOMException('Preview preparation cancelled','AbortError'));
    signal?.addEventListener('abort',onAbort,{once:true});
    if(signal?.aborted)onAbort();
  });
  // These installation-owned lookups are read-only. A late result is consumed
  // by Promise.race but cannot resume the rejected launch continuation.
  try{return await Promise.race([work,stopped]);}
  finally{clearTimeout(timer);signal?.removeEventListener('abort',onAbort);}
}
async function fixedOwnerIdentity(powershellPath,{signal}={}){
  signal?.throwIfAborted();
  if(process.platform!=='win32')throw Error('map_native_preview_windows_required');
  const script='$ErrorActionPreference="Stop"; (Get-Process -Id '+process.pid+').StartTime.ToUniversalTime().Ticks.ToString()';
  const child=spawn(powershellPath,['-NoProfile','-NonInteractive','-Command',script],{windowsHide:true,shell:false,stdio:['ignore','pipe','pipe']});
  const chunks=[];let count=0,failed=null,childClosed=false;
  const closed=new Promise(done=>child.once('close',code=>{childClosed=true;done(code);}));
  function stop(error){
    failed??=error;
    // This child executes only the fixed Get-Process identity query. Never kill
    // the construction runner/engine or an inferred PID to cancel preparation.
    if(!childClosed)child.kill();
  }
  const onAbort=()=>stop(signal.reason??new DOMException('Owner probe cancelled','AbortError'));
  const timer=setTimeout(()=>stop(Error('map_native_preview_owner_probe_timeout')),preparationTimeoutMs);
  signal?.addEventListener('abort',onAbort,{once:true});
  child.stdout.on('data',bytes=>{count+=bytes.length;if(count<=256)chunks.push(bytes);else failed=Error('map_native_preview_owner_probe_budget_exceeded');});
  child.stderr.on('data',()=>{});child.once('error',error=>{failed=error;});
  let code;
  try{if(signal?.aborted)onAbort();code=await closed;}
  finally{clearTimeout(timer);signal?.removeEventListener('abort',onAbort);}
  const startTicks=Buffer.concat(chunks).toString('utf8').trim();
  if(failed)throw failed;
  if(code!==0||!/^\d{1,20}$/.test(startTicks))throw Error('map_native_preview_owner_identity_unconfirmed');
  return {processId:process.pid,startTicks};
}
async function bounded(work,timeoutMs){let timer;try{return await Promise.race([work,new Promise((_,reject)=>{
  timer=setTimeout(()=>reject(Error('map_native_preview_settlement_unresolved')),timeoutMs);
})]);}finally{clearTimeout(timer);}}
function trustedScript(path){
  // The fixed publisher runner may be outside the consumer project. Only the
  // trusted host chooses it; pin both its real file and bytes, never model args.
  const file=resolve(path);
  for(let item=file;;item=dirname(item)){
    const info=lstatSync(item);if(info.isSymbolicLink())throw Error('map_native_preview_panel_script_reparse_rejected');
    if(item===file&&!info.isFile())throw Error('map_native_preview_panel_job_file_required');
    if(dirname(item)===item)break;
  }
  return {path:file,sha256:sha(readFileSync(file))};
}

export const isMapNativePreviewAdapter=adapter=>installed.has(adapter);
export const isMapNativePreviewFixtureAdapter=adapter=>fixtures.has(adapter);

export function createMapNativePreviewAdapter({projectRoot,catalogPath,panelJobPath,controlDirectoryRoot,
  powershellPath='pwsh.exe',resolveDraftBinding,settlementTimeoutMs=30_000,maxJobs=16,fixtureRunner,enableEditorProperties=false,enableEditorMaterials=false,
  enableEditorSurfaceObservations=false}={}){
  for(const [name,value] of Object.entries({projectRoot,catalogPath,panelJobPath,controlDirectoryRoot,powershellPath}))
    if(typeof value!=='string'||!value||name==='projectRoot'&&!isAbsolute(value))throw Error('map_native_preview_'+name+'_invalid');
  if(typeof resolveDraftBinding!=='function')throw Error('map_native_preview_trusted_resolver_required');
  if(typeof enableEditorProperties!=='boolean')throw Error('map_native_preview_editor_property_permission_invalid');
  if(typeof enableEditorMaterials!=='boolean'||enableEditorMaterials&&!enableEditorProperties)throw Error('map_native_preview_editor_material_permission_invalid');
  if(typeof enableEditorSurfaceObservations!=='boolean'||enableEditorSurfaceObservations&&!enableEditorProperties)throw Error('map_native_preview_editor_surface_permission_invalid');
  number(settlementTimeoutMs,'map_native_preview_settlement_timeout',1,600_000);number(maxJobs,'map_native_preview_job_budget',1,128);
  if(fixtureRunner!==undefined&&(!fixtureRunner||fixtureRunner.kind!=='offline_fixture'||typeof fixtureRunner.start!=='function'||typeof fixtureRunner.ownerIdentity!=='function'))throw Error('map_native_preview_fixture_runner_invalid');
  const root=resolve(projectRoot),catalog=resolve(root,catalogPath),panel=resolve(root,panelJobPath),controlRoot=resolve(root,controlDirectoryRoot);
  const panelIdentity=trustedScript(panel);
  const jobs=new Map(),blocked=new Set(),closedSessions=new Set(),settlements=new Map();let closing=false;
  const deploymentBinding=sha(JSON.stringify({projectRoot:root,catalogPath:catalog,panelJobPath:panel,panelJobSha256:panelIdentity.sha256,controlDirectoryRoot:controlRoot,
    policy:'controlled-native-preview-v1',executionMode:fixtureRunner?'offline_fixture':'native_visible',preparationTimeoutMs,settlementTimeoutMs,maxJobs,
    ...(enableEditorProperties?{editorProperties:'owned-visible-public-property-v1'}:{}),
    ...(enableEditorMaterials?{editorMaterials:'owned-visible-public-material-v1'}:{}),
    ...(enableEditorSurfaceObservations?{editorSurfaceObservations:'owned-visible-native-bounds-readonly-v1'}:{})}));
  function owner(sessionId){if(!sessionIdentity(sessionId))throw Error('map_native_preview_session_invalid');return sessionId;}
  function active(sessionId){owner(sessionId);if(closing||closedSessions.has(sessionId)||blocked.has(sessionId))throw Error('map_native_preview_scope_closing');}
  function owned(jobId,sessionId){owner(sessionId);const job=jobs.get(jobId);if(!opaque(jobId)||!job||job.sessionId!==sessionId)throw Error('map_native_preview_job_not_owned');return job;}
  function publicJob(job){return {schema:'ai.native.agent_map_preview_job.v1',jobId:job.jobId,draftJobId:job.draftJobId,status:job.status,
    stage:job.stage,message:messages[job.status],startedAt:job.startedAt,finishedAt:job.finishedAt??null,cancelRequested:job.cancelRequested,
    stopConfirmed:job.stopConfirmed===true,transactionSettled:job.transactionSettled===true,nativeZeroResidueVerified:job.nativeZeroResidueVerified===true,
    remainingSessionEntityCount:job.remainingSessionEntityCount??null,historySessionResidue:job.historySessionResidue??null,
    mapId:job.mapId??null,sourcePlanSha256:job.planSha256??null,errorCode:job.errorCode??null,errorDetail:cleanDetail(job.errorDetail),
    visiblePreviewReady:job.status==='ready',nativeConstructionDispatched:job.nativeConstructionDispatched??null,
    ...(enableEditorProperties?{editorPropertyBusy:!!job.propertyPending&&!job.propertyPending.settled,editorPropertyUnconfirmed:job.propertyPending?.unknown===true}:{}),
    executionMode:fixtureRunner?'offline_fixture':'native_visible',...boundary};}
  function propertyReply(value,operation,job){
    if(value?.schema!=='ai.native.editor_property_reply.v1'||value.requestId!==operation.requestId||value.operation!==operation.operation)return null;
    if(!['completed','rejected','unknown'].includes(value.status))throw Error('editor_property_reply_invalid');
    if(value.status==='unknown')return value;
    validateEditorPropertyReply(value,{operation:operation.operation,observation:operation.observation,changes:operation.changes,expectedSurfaceType:operation.expectedSurfaceType});
    if(value.status==='completed'&&operation.operation==='observe_surfaces'&&value.surfaceContext.planSha256!==job.planSha256)
      throw Error('editor_surface_plan_binding_mismatch');
    return value;
  }
  async function readPropertyReply(job,operation){
    if(operation.fixtureReply!==undefined)return propertyReply(operation.fixtureReply,operation,job);
    try{return propertyReply(await readJson(await safeLocalPath(root,join(job.directory,'editor-property.reply.json')),262_144),operation,job);}
    catch(error){if(error.code==='ENOENT'||error instanceof SyntaxError)return null;throw error;}
  }
  async function confirmProperty(job,operation){
    const reply=await readPropertyReply(job,operation);
    if(!reply||reply.status==='unknown')throw Error('editor_property_request_unconfirmed');
    operation.reply=reply;operation.settled=true;operation.unknown=false;
    return reply;
  }
  async function drainProperty(job){
    const operation=job.propertyPending;
    if(!operation)return;
    if(operation.work)await operation.work.catch(()=>{});
    if(operation.dispatched&&!operation.settled){
      try{await confirmProperty(job,operation);}
      catch{operation.unknown=true;job.propertyOutcomeUnknown=true;}
    }
    // An unknown edit is never replayed or reported as verified. The controlled
    // runner seals its serial public dispatch before clear/exit; actual strict
    // cleanup may still close the preview, independently of the edit verdict.
  }
  async function dispatchProperty(job,operation,signal){
    let temporary;
    try{
      signal?.throwIfAborted();active(job.sessionId);if(job.childClosed)throw Error('editor_property_preview_not_ready');await refresh(job);
      signal?.throwIfAborted();active(job.sessionId);
      if(job.propertySealed||job.cancelRequested||job.childClosed||job.status!=='ready')throw Error('editor_property_preview_not_ready');
      const request={schema:'ai.native.editor_property_request.v1',requestId:operation.requestId,operation:operation.operation,
        ...(operation.observation===undefined?{}:{observation:operation.observation}),...(operation.changes===undefined?{}:{changes:operation.changes}),
        ...(operation.expectedSurfaceType===undefined?{}:{expectedSurfaceType:operation.expectedSurfaceType})};
      const encoded=JSON.stringify(request);if(Buffer.byteLength(encoded,'utf8')>65_536)throw Error('editor_property_request_budget_exceeded');
      if(fixtureRunner){
        if(typeof fixtureRunner.requestProperty!=='function')throw Error('editor_property_fixture_transport_missing');
        signal?.throwIfAborted();if(job.propertySealed||job.cancelRequested)throw Error('editor_property_dispatch_sealed');
        operation.dispatched=true;
        // Only an explicit offline fixture can provide this seam. It is never
        // installed as the production transport or promoted to a Native proof.
        operation.fixtureWork=Promise.resolve().then(()=>fixtureRunner.requestProperty({request,directory:job.directory,jobId:job.jobId}));
        operation.fixtureWork.then(value=>{operation.fixtureReply=value;},()=>{});
      }else{
        const path=await safeLocalPath(root,join(job.directory,'editor-property.request.json'));
        temporary=await safeLocalPath(root,join(job.directory,'editor-property.'+operation.requestId+'.tmp'));
        await writeFile(temporary,encoded,{flag:'wx'});
        signal?.throwIfAborted();active(job.sessionId);
        if(job.propertySealed||job.cancelRequested)throw Error('editor_property_dispatch_sealed');
        // Own a possibly dispatched mailbox before the publication await. Stop
        // cannot clear the engine while this request's outcome is still unknown.
        operation.dispatched=true;await rename(temporary,path);temporary=null;
      }
      const deadline=Date.now()+settlementTimeoutMs;
      do{
        const reply=await readPropertyReply(job,operation);
        if(reply&&reply.status!=='unknown'){
          operation.reply=reply;operation.settled=true;return reply;
        }
        if(reply?.status==='unknown')throw Error('editor_property_request_unconfirmed');
        await new Promise(done=>setTimeout(done,20));
      }while(Date.now()<deadline);
      throw Error('editor_property_request_unconfirmed');
    }catch(error){
      if(operation.dispatched&&!operation.settled){operation.unknown=true;markUnresolved(job,error);
        throw Error('editor_property_request_unconfirmed',{cause:error});}
      else operation.settled=true;
      throw error;
    }finally{if(temporary)await unlink(temporary).catch(()=>{});}
  }
  async function requestStop(job){
    job.cancelRequested=true;job.propertySealed=true;job.preparationAbort?.abort(new DOMException('Preview preparation cancelled','AbortError'));
    if(!terminal.has(job.status)){job.status='stopping';job.stage='waiting_for_native_cleanup';}
    await drainProperty(job);
    if(job.directory){const path=await safeLocalPath(root,join(job.directory,'stop.request'));await writeFile(path,'controlled Agent stop\n',{flag:'a'});}
  }
  function markUnresolved(job,error){job.status='unresolved';job.stage='native_settlement_unconfirmed';job.errorCode='map_native_preview_settlement_unresolved';job.errorDetail=error?.message??String(error);blocked.add(job.sessionId);}
  function validateTerminal(report,job){
    if(report?.schema!=='ai.native.panel_job_report.v1'||report.controlledAgentLifecycle!==true||
      report.stopConfirmed!==true||report.transactionSettled!==true||report.nativeZeroResidueVerified!==true||
      report.remainingSessionEntityCount!==0||report.historySessionResidue!==0||report.productionSceneModified!==false||
      report.automaticMovementIssued!==false)throw Error('map_native_preview_strict_cleanup_receipt_required');
    if(report.mapId!==job.mapId)throw Error('map_native_preview_receipt_map_mismatch');
    if(typeof report.sourcePlanSha256!=='string'||!/^[a-f0-9]{64}$/i.test(report.sourcePlanSha256)||report.sourcePlanSha256.toLowerCase()!==job.planSha256)throw Error('map_native_preview_receipt_plan_mismatch');
    const construction=report.cleanup?.construction;
    if(construction?.proof==='not_dispatched'){
      if(construction.processStarted!==false)throw Error('map_native_preview_not_dispatched_receipt_invalid');
      return false;
    }
    if(construction?.proof==='owned_host_exited_before_dispatch'){
      if(construction.processStarted!==true||construction.nativeConstructionDispatched!==false||construction.processExit?.confirmed!==true)
        throw Error('map_native_preview_not_dispatched_receipt_invalid');
      return false;
    }
    if(!construction||construction.processExit?.confirmed!==true)throw Error('map_native_preview_process_exit_receipt_required');
    const clears=construction.clearResults,ids=construction.sessionIds,inspections=construction.inspectResults;
    if(!Array.isArray(ids)||ids.length===0||ids.some(id=>typeof id!=='string'||!/^[a-zA-Z0-9_.-]{1,128}$/.test(id))||new Set(ids).size!==ids.length||
      !Array.isArray(clears)||clears.length!==ids.length||!Array.isArray(inspections)||inspections.length!==ids.length)throw Error('map_native_preview_native_clear_receipt_required');
    for(let index=0;index<clears.length;index++){
      const clear=clears[index];
      const native=clear.payload?.outputJson;
      if(clear.ok!==true||clear.payload?.status!=='Completed'||!native||native.sessionId!==ids[index]||
        native.remainingSessionEntityCount!==0||native.historySessionResidue!==0||native.saveOperationCount!==0||native.productionContentMutated!==false)
        throw Error('map_native_preview_native_clear_receipt_required');
      if(inspections[index]?.expectedSessionId!==ids[index]||inspections[index]?.ok!==false||inspections[index]?.payload?.errorCode!=='session_not_found')throw Error('map_native_preview_session_absence_receipt_required');
    }
    return true;
  }
  async function finish(job){
    if(!job.childClosed)return;
    try{
      await drainProperty(job);
      const report=await readJson(await safeLocalPath(root,join(job.directory,'session.report.json')));
      job.nativeConstructionDispatched=validateTerminal(report,job);
      job.report=report;job.stopConfirmed=true;job.transactionSettled=true;job.nativeZeroResidueVerified=true;
      job.remainingSessionEntityCount=0;job.historySessionResidue=0;job.finishedAt=new Date().toISOString();
      job.status=report.status==='cancelled'?'cancelled':report.status==='construction_preview_closed'?'stopped':'failed';
      job.stage='native_settlement_confirmed';job.errorCode=job.status==='failed'?'map_native_preview_failed':null;job.errorDetail=report.failure??null;
    }catch(error){markUnresolved(job,error);}
  }
  async function refresh(job){
    if(job.childClosed){await finish(job);return;}
    if(!job.directory||job.cancelRequested)return;
    try{
      const state=await readJson(await safeLocalPath(root,join(job.directory,'state.json')),64_000);
      if(state.controlledAgentLifecycle!==true||state.automaticMovementIssued!==false||state.mode!=='construction_showcase')return;
      if(state.status==='ready_for_construction_preview'){
        if(state.mapId!==job.mapId||typeof state.sourcePlanSha256!=='string'||state.sourcePlanSha256.toLowerCase()!==job.planSha256)throw Error('map_native_preview_ready_plan_binding_required');
        if(!Number.isSafeInteger(state.processId)||state.processId<1||typeof state.processStartTicks!=='string'||!/^\d{1,20}$/.test(state.processStartTicks))throw Error('map_native_preview_ready_process_identity_required');
        job.status='ready';job.stage='visible_native_preview';job.nativeConstructionDispatched=true;job.readyState=state;
      }else if(state.status==='constructing'){job.status='constructing';job.stage='native_construction';}
    }catch(error){if(error.code!=='ENOENT'&&!(error instanceof SyntaxError)){job.errorCode='map_native_preview_state_unreadable';job.errorDetail=error.message;}}
  }
  async function launch(job,signal){
    let stdout,stderr;
    try{
      active(job.sessionId);signal?.throwIfAborted();
      const binding=await boundedReadOnly(Promise.resolve().then(()=>resolveDraftBinding({draftJobId:job.draftJobId,sessionId:job.sessionId})),
        {signal:job.preparationAbort.signal,errorCode:'map_native_preview_draft_binding_timeout'});
      if(!binding||typeof binding.mapId!=='string'||!/^[a-zA-Z0-9][a-zA-Z0-9_.:-]{0,127}$/.test(binding.mapId)||typeof binding.planPath!=='string')throw Error('map_native_preview_draft_binding_invalid');
      const planPath=await safeLocalPath(root,binding.planPath);job.mapId=binding.mapId;job.planPath=planPath;
      const planStat=await lstat(planPath);if(!planStat.isFile()||planStat.isSymbolicLink()||planStat.size>2_000_000)throw Error('map_native_preview_plan_file_invalid');
      job.planSha256=sha(await readFile(planPath));
      if(binding.planSha256!==undefined&&(typeof binding.planSha256!=='string'||binding.planSha256.toLowerCase()!==job.planSha256))throw Error('map_native_preview_plan_hash_changed');
      const catalogFile=await safeLocalPath(root,catalog),catalogDocument=await readJson(catalogFile);
      const matches=(catalogDocument.maps??[]).filter(map=>map.id===binding.mapId&&typeof map.planPath==='string'&&samePath(resolve(root,map.planPath),planPath));
      if(matches.length!==1)throw Error('map_native_preview_catalog_binding_changed');
      const panelNow=trustedScript(panel);
      if(panelNow.sha256!==panelIdentity.sha256)throw Error('map_native_preview_panel_script_changed');
      const panelFile=panelNow.path;
      await safeLocalPath(root,controlRoot);await mkdir(controlRoot,{recursive:true});await safeLocalPath(root,controlRoot);
      job.directory=await safeLocalPath(root,join(controlRoot,job.jobId));await mkdir(job.directory);
      if(job.cancelRequested||closing||closedSessions.has(job.sessionId)||blocked.has(job.sessionId)||signal?.aborted){
        job.status='cancelled';job.stage='cancelled_before_dispatch';job.stopConfirmed=true;job.transactionSettled=true;
        job.nativeZeroResidueVerified=true;job.nativeConstructionDispatched=false;job.remainingSessionEntityCount=0;job.historySessionResidue=0;job.finishedAt=new Date().toISOString();return;
      }
      const identity=await (fixtureRunner?boundedReadOnly(Promise.resolve().then(()=>fixtureRunner.ownerIdentity()),
        {signal:job.preparationAbort.signal,errorCode:'map_native_preview_owner_probe_timeout'}):
        fixedOwnerIdentity(powershellPath,{signal:job.preparationAbort.signal}));
      if(!identity||identity.processId!==process.pid||typeof identity.startTicks!=='string'||!/^\d{1,20}$/.test(identity.startTicks))throw Error('map_native_preview_owner_identity_unconfirmed');
      if(job.cancelRequested||signal?.aborted||closing||closedSessions.has(job.sessionId)||blocked.has(job.sessionId)){
        job.status='cancelled';job.stage='cancelled_before_dispatch';job.stopConfirmed=true;job.transactionSettled=true;job.nativeZeroResidueVerified=true;
        job.nativeConstructionDispatched=false;job.remainingSessionEntityCount=0;job.historySessionResidue=0;job.finishedAt=new Date().toISOString();return;
      }
      // Recheck immediately before dispatch. The shared PS runner validates the
      // same expected Plan identity at its own construction boundary.
      if(sha(await readFile(planPath))!==job.planSha256)throw Error('map_native_preview_plan_hash_changed');
      stdout=await open(await safeLocalPath(root,join(job.directory,'stdout.log')),'wx');
      stderr=await open(await safeLocalPath(root,join(job.directory,'stderr.log')),'wx');
      if(job.cancelRequested||signal?.aborted||closing||closedSessions.has(job.sessionId)||blocked.has(job.sessionId)){
        job.status='cancelled';job.stage='cancelled_before_dispatch';job.stopConfirmed=true;job.transactionSettled=true;job.nativeZeroResidueVerified=true;
        job.nativeConstructionDispatched=false;job.remainingSessionEntityCount=0;job.historySessionResidue=0;job.finishedAt=new Date().toISOString();return;
      }
      const args=['-NoProfile','-NonInteractive','-File',panelFile,'-ProjectRoot',root,'-CatalogPath',catalogFile,'-MapId',job.mapId,
        '-Mode','construction_showcase','-ControlDirectory',job.directory,'-OwnerProcessId',String(identity.processId),'-OwnerStartTicks',identity.startTicks,
        '-ExpectedPlanPath',job.planPath,'-ExpectedPlanSha256',job.planSha256,'-ControlledAgentLifecycle'];
      if(enableEditorProperties)args.push('-EnableEditorProperties');
      const spawnOptions={windowsHide:true,shell:false,stdio:['ignore',stdout.fd,stderr.fd]};
      const child=fixtureRunner?fixtureRunner.start({args,spawnOptions,directory:job.directory,jobId:job.jobId,mapId:job.mapId,planPath:job.planPath,planSha256:job.planSha256}):spawn(powershellPath,args,spawnOptions);
      if(!child||typeof child.once!=='function')throw Error('map_native_preview_child_process_required');
      job.child=child;job.dispatched=true;job.status='constructing';job.stage='native_construction';
      job.childClosedPromise=new Promise(done=>{
        child.once('error',error=>{job.childError=error.message;});
        child.once('close',(code,signalName)=>{job.childClosed=true;job.childExitCode=code;job.childExitSignal=signalName;done();});
      });
      job.completion=job.childClosedPromise.then(()=>finish(job));
      if(job.cancelRequested||signal?.aborted||closing||closedSessions.has(job.sessionId)||blocked.has(job.sessionId))await requestStop(job);
    }catch(error){
      if(!job.dispatched){job.status=job.cancelRequested||signal?.aborted?'cancelled':'failed';job.stage='not_dispatched';job.stopConfirmed=true;job.transactionSettled=true;
        job.nativeZeroResidueVerified=true;job.nativeConstructionDispatched=false;job.remainingSessionEntityCount=0;job.historySessionResidue=0;
        job.finishedAt=new Date().toISOString();job.errorCode='map_native_preview_start_rejected';job.errorDetail=error.message;}
      else markUnresolved(job,error);
    }finally{job.preparationAbort=null;await stdout?.close();await stderr?.close();}
  }
  async function settle(job){
    try{await bounded(requestStop(job),settlementTimeoutMs);
      await bounded(Promise.resolve(job.startTask).then(async()=>{await job.completion;await refresh(job);}),settlementTimeoutMs);}
    catch(error){markUnresolved(job,error);}
    if(job.stopConfirmed!==true||job.transactionSettled!==true||job.nativeZeroResidueVerified!==true){markUnresolved(job,Error('map_native_preview_settlement_unresolved'));}
    return publicJob(job);
  }
  async function settleSession(sessionId,permanent=false){
    owner(sessionId);if(permanent)closedSessions.add(sessionId);blocked.add(sessionId);
    if(settlements.has(sessionId))return settlements.get(sessionId);
    const task=(async()=>{const outcomes=await Promise.all([...jobs.values()].filter(job=>job.sessionId===sessionId).map(settle));
      if(outcomes.some(result=>!result.stopConfirmed||!result.transactionSettled||!result.nativeZeroResidueVerified))throw Error('map_native_preview_settlement_unresolved');
      blocked.delete(sessionId);return {status:closedSessions.has(sessionId)?'closed':'quiescent',stopConfirmed:true,transactionSettled:true,...boundary};
    })().finally(()=>settlements.delete(sessionId));settlements.set(sessionId,task);return task;
  }
  const api={projectRoot:root,deploymentBinding,executionMode:fixtureRunner?'offline_fixture':'native_visible',supportsEditorProperties:enableEditorProperties,
    supportsEditorMaterials:enableEditorMaterials,supportsEditorSurfaceObservations:enableEditorSurfaceObservations,
    async start(input,{sessionId,signal,projectRoot:executionRoot}={}){
      assertArguments(input,['draftJobId'],['draftJobId']);active(sessionId);signal?.throwIfAborted();
      if(!opaque(input.draftJobId))throw Error('map_native_preview_draft_job_invalid');
      if(executionRoot!==undefined&&(typeof executionRoot!=='string'||!samePath(executionRoot,root)))throw Error('map_native_preview_project_binding_mismatch');
      if(jobs.size>=maxJobs)throw Error('map_native_preview_job_budget_exceeded');
      if([...jobs.values()].some(job=>job.stopConfirmed!==true||job.transactionSettled!==true||job.nativeZeroResidueVerified!==true||job.status==='unresolved'))throw Error('map_native_preview_owned_preview_active');
      const job={jobId:token(),sessionId,draftJobId:input.draftJobId,status:'preparing',stage:'binding_shared_draft',startedAt:new Date().toISOString(),cancelRequested:false,
        preparationAbort:new AbortController()};
      jobs.set(job.jobId,job);const onAbort=()=>{requestStop(job).catch(error=>markUnresolved(job,error));};signal?.addEventListener('abort',onAbort,{once:true});
      job.startTask=Promise.resolve().then(()=>launch(job,signal));
      try{await job.startTask;if(signal?.aborted){await settle(job);signal.throwIfAborted();}return publicJob(job);}
      finally{signal?.removeEventListener('abort',onAbort);}
    },
    async poll(input,{sessionId}={}){assertArguments(input,['jobId'],['jobId']);const job=owned(input.jobId,sessionId);await refresh(job);return publicJob(job);},
    async cancel(input,{sessionId}={}){assertArguments(input,['jobId'],['jobId']);const job=owned(input.jobId,sessionId);const result=await settle(job);if(result.stopConfirmed&&result.transactionSettled){
      if(![...jobs.values()].some(other=>other.sessionId===sessionId&&!other.stopConfirmed))blocked.delete(sessionId);
    }return result;},
    async requestEditorProperty(input,{sessionId,signal}={}){
      assertArguments(input,['jobId','operation','observation','changes','expectedSurfaceType'],['jobId','operation']);
      const job=owned(input.jobId,sessionId);active(sessionId);signal?.throwIfAborted();
      if(!enableEditorProperties)throw Error('editor_property_not_installed');
      const material=['list_materials','set_material'].includes(input.operation),reading=['list','list_materials','observe_surfaces'].includes(input.operation);
      if(material&&!enableEditorMaterials)throw Error('editor_material_not_installed');
      if(input.operation==='observe_surfaces'&&!enableEditorSurfaceObservations)throw Error('editor_surface_observation_not_installed');
      if(!['list','set','list_materials','set_material','observe_surfaces'].includes(input.operation)||reading&&(input.observation!==undefined||input.changes!==undefined)||
        !reading&&(!input.observation||!input.changes)||input.operation!=='set_material'&&input.expectedSurfaceType!==undefined)throw Error('editor_property_arguments_invalid');
      if(input.operation==='set'){validateEditorPropertyObservation(input.observation);validateEditorPropertyChanges(input.changes);}
      if(input.operation==='set_material'){validateEditorMaterialObservation(input.observation);validateEditorMaterialChanges(input.changes);
        validateEditorMaterialTargetType(input.expectedSurfaceType,input.observation);}
      if(job.propertySealed||job.cancelRequested||job.childClosed)throw Error('editor_property_dispatch_sealed');
      if(job.propertyPending&&!job.propertyPending.settled)throw Error('editor_property_request_busy');
      const operation={requestId:token(),operation:input.operation,observation:input.observation===undefined?undefined:structuredClone(input.observation),
        changes:input.changes===undefined?undefined:structuredClone(input.changes),expectedSurfaceType:input.expectedSurfaceType,dispatched:false,settled:false,unknown:false};
      job.propertyPending=operation;operation.work=Promise.resolve().then(()=>dispatchProperty(job,operation,signal));
      return operation.work;
    },
    hasActiveSession(sessionId){owner(sessionId);return blocked.has(sessionId)||[...jobs.values()].some(job=>job.sessionId===sessionId&&
      (job.stopConfirmed!==true||job.transactionSettled!==true||job.nativeZeroResidueVerified!==true||job.status==='unresolved'));},
    // Application evidence/capture seam, deliberately absent from model tools.
    describeOwnedJob(input,{sessionId}={}){assertArguments(input,['jobId'],['jobId']);const job=owned(input.jobId,sessionId);return {
      jobId:job.jobId,draftJobId:job.draftJobId,projectRoot:root,directory:job.directory??null,
      sessionPath:job.directory?join(job.directory,'construction.session.json'):null,
      reportPath:job.directory?join(job.directory,'session.report.json'):null,
      planPath:job.planPath??null,planSha256:job.planSha256??null,processId:job.child?.pid??null,
    };},
    cancelSession:sessionId=>settleSession(sessionId),closeSession:sessionId=>settleSession(sessionId,true),
    async close(){closing=true;for(const job of jobs.values())job.cancelRequested=true;
      const outcomes=await Promise.allSettled([...new Set([...jobs.values()].map(job=>job.sessionId))].map(sessionId=>settleSession(sessionId,true)));
      if(outcomes.some(outcome=>outcome.status==='rejected'))throw Error('map_native_preview_settlement_unresolved');
      return {status:'closed',stopConfirmed:true,transactionSettled:true,...boundary};
    },
  };
  freeze(api);(fixtureRunner?fixtures:installed).add(api);return api;
}
