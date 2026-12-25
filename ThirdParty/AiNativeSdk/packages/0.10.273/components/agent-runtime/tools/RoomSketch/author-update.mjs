// Project-bound offline jobs. Browser input never selects a path or command.
import {readFile,writeFile,mkdir,lstat,rename,open} from 'node:fs/promises';
import {resolve,join,relative,sep,dirname,isAbsolute} from 'node:path';
import {randomBytes} from 'node:crypto';
import {spawn} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import {parseMapFile,createMapFile,mapTitle} from './files.mjs';
const token=()=>randomBytes(16).toString('hex'),valid=id=>/^[a-f0-9]{32}$/.test(id??'');
const read=async p=>JSON.parse((await readFile(p,'utf8')).replace(/^\uFEFF/,''));
const boundary={runtimeVerified:false,actorPlaytestAuthorized:false,productionSceneModified:false,gameStarted:false,llmCalls:0};
async function save(p,data){const temp=p+'.'+token()+'.tmp';await writeFile(temp,JSON.stringify(data,null,2),{flag:'wx'});await rename(temp,p);}
export async function safeLocalPath(root,path){
 const full=resolve(root,path),rel=relative(root,full);
 if(!rel||isAbsolute(rel)||rel==='..'||rel.startsWith('..'+sep)||resolve(root,rel)!==full)throw Error('author_update_path_outside_project');
 for(let p=full;;p=dirname(p)){
  try{if((await lstat(p)).isSymbolicLink())throw Error('author_update_reparse_path_rejected');}catch(e){if(e.code!=='ENOENT')throw e;}
  if(p===root)break;
 }
 return full;
}
async function importerFile(path){
 const full=resolve(path),stat=await lstat(full);
 if(!stat.isFile()||stat.isSymbolicLink())throw Error('author_update_importer_file_required');
 for(let p=dirname(full);;p=dirname(p)){
  if((await lstat(p)).isSymbolicLink())throw Error('author_update_reparse_path_rejected');
  if(dirname(p)===p)break;
 }
 return full;
}
function settlementTimeout(options={}){
 const value=options.timeoutMs??30_000;
 if(!Number.isSafeInteger(value)||value<1||value>600_000)throw Error('author_update_settlement_timeout_invalid');
 return value;
}
async function boundedSettlement(work,timeoutMs){
 let timer;
 try{return await Promise.race([work.then(()=>true),new Promise(done=>{timer=setTimeout(()=>done(false),timeoutMs);})]);}
 finally{clearTimeout(timer);}
}
export function createAuthorUpdater(options={},documentDirectory=null){
 // Paths and the optional test/application launch seam belong to trusted host
 // configuration, never to start(document/contextId) or a model tool payload.
 const config=options.authorUpdate?{...options.authorUpdate}:null,root=config?resolve(config.projectRoot):null;
 if(config?.launchImporter!==undefined&&typeof config.launchImporter!=='function')throw Error('author_update_launcher_invalid');
 const jobs=new Map(),tasks=new Map(),pendingStarts=new Set(),pendingFinalizations=new Map(),finalizing=new Map();let active=false,closing=false;
 const base=root?join(root,'AiNative/Authoring/RoomSketch'):null;
 async function resolveImporter(){
  if(config.importerPath!==undefined){
   if(typeof config.importerPath!=='string'||!config.importerPath)throw Error('author_update_importer_path_invalid');
   return importerFile(await safeLocalPath(root,config.importerPath));
  }
  // Installed SDK: tools/RoomSketch beside tools/Import*. Publisher checkout:
  // Tools/RoomSketch beside Tools/AiNativeSdk, using the very same importer.
  const installed=fileURLToPath(new URL('../Import-AiNativeRoomSketch.ps1',import.meta.url));
  try{return await importerFile(installed);}catch(e){if(e.code!=='ENOENT')throw e;}
  return importerFile(fileURLToPath(new URL('../AiNativeSdk/Import-AiNativeRoomSketch.ps1',import.meta.url)));
 }
 function jobFor(id){if(!valid(id)||!jobs.has(id))throw Error('任务不存在或服务已重启；请保留画布，从启动器检查最新地图。');return jobs.get(id);}
 function settlementView(job,timedOut=false){
  const value=structuredClone(job);
  if(timedOut||!job.stopConfirmed||!job.transactionSettled||!job.receiptSaved){
   return {...value,jobStatus:job.status,status:'unresolved',settlementStatus:'unresolved',
    settlementReason:timedOut?'settlement_timeout':job.settlementError??'transaction_receipt_unresolved'};
  }
  return {...value,settlementStatus:'settled'};
 }
 async function context(id){
  if(!valid(id))throw Error('地图身份无效，请重新打开地图。');
  const file=await safeLocalPath(root,join(base,id,'context.json'));
  try{return await read(file);}catch(e){if(e.code!=='ENOENT')throw e;}
  if(!documentDirectory)throw Error('地图身份已过期，请从启动器重新打开。');
  const ticketPath=join(documentDirectory,id+'.json');
  const stat=await lstat(ticketPath);if(!stat.isFile()||stat.isSymbolicLink()||stat.size>2_000_000)throw Error('Invalid document ticket');
  const ticket=await read(ticketPath);
  if(ticket.updateBinding?.projectRoot!==config.projectRoot||ticket.updateBinding?.catalogPath!==config.catalogPath)throw Error('地图不是由当前项目启动器打开的，请重新打开。');
  return {id,mapId:ticket.updateBinding.mapId??null,planPath:ticket.updateBinding.planPath??null};
 }
 async function persistFinishedJob(job,ctx,terminalStatus=job.status,terminalMessage=job.message){
  if(finalizing.has(job.id))return finalizing.get(job.id);
  const work=(async()=>{
    const dir=join(base,ctx.id,job.id),contextPath=join(base,ctx.id,'context.json');
    const terminal={...job,status:terminalStatus,stage:terminalStatus,message:terminalMessage,receiptSaved:true};
    if(pendingFinalizations.has(job.id))delete terminal.settlementError;
    try{
     await save(join(dir,'job.json'),terminal);
     // Keep the pending identity through durable terminal receipt persistence.
     // A restart between these writes may recover only that confirmed receipt.
     if(job.stopConfirmed&&job.transactionSettled){
      const current=await read(await safeLocalPath(root,contextPath));
      if(current.id!==ctx.id||(current.pendingJobId&&current.pendingJobId!==job.id))throw Error('author_update_context_changed');
      const cleared={...current,...ctx};delete cleared.pendingJobId;
      await save(contextPath,cleared);delete ctx.pendingJobId;
     }
     // A metadata retry stays unresolved in memory until both writes finish.
     job.status=job.stage=terminalStatus;job.message=terminalMessage;job.receiptSaved=true;
     if(pendingFinalizations.has(job.id))delete job.settlementError;
     pendingFinalizations.delete(job.id);
    }catch(e){
     // Retry only this instance's metadata, after actual stop and transaction
     // confirmation. Never restart/replay an importer to repair a receipt.
     if(job.stopConfirmed&&job.transactionSettled)pendingFinalizations.set(job.id,{ctx,terminalStatus,terminalMessage});
     job.receiptSaved=false;job.status=job.stage='unresolved';job.settlementError='author_update_job_receipt_write_failed';job.message=e.message;
     // The earlier terminal file must not remain a cross-updater success proof
     // when pending-context persistence subsequently failed.
     try{await save(join(dir,'job.json'),job);}catch{}
   }
    active=!job.stopConfirmed||!job.transactionSettled||!job.receiptSaved;
  })().finally(()=>finalizing.delete(job.id));
  finalizing.set(job.id,work);return work;
 }
 async function run(job,ctx,document,importer){
  const dir=join(base,ctx.id,job.id),resultPath=join(dir,'import.report.json'),progress=join(dir,'progress.json'),cancel=join(dir,'cancel.request');
  const finish=async value=>save(join(dir,'job.json'),value??job);
  try{
   await mkdir(await safeLocalPath(root,dir),{recursive:true});
   const source=join(dir,'map.json');await writeFile(source,JSON.stringify(document,null,2),{flag:'wx'});
   job.savedPath=source;job.reportPath=resultPath;job.stage='validating';await finish();
   ctx.pendingJobId=job.id;await save(join(base,ctx.id,'context.json'),ctx);
   if(job.cancelRequested){
    await writeFile(cancel,'cancel');
    // Nothing was dispatched. Persist this precise cancellation receipt rather
    // than starting an importer merely to have it observe a pre-existing stop.
    await save(resultPath,{schema:'ai.native.room_sketch_import.v1',status:'cancelled',
     dispatchAttempted:false,catalogCommitted:false,...boundary});
   }
   const args=['-NoProfile','-NonInteractive','-File',importer,'-ProjectRoot',root,'-CatalogPath',config.catalogPath,'-SourcePath',source,'-ReportPath',resultPath,'-Title',mapTitle(document.sketch),'-ProgressPath',progress,'-CancelPath',cancel];
   if(ctx.mapId)args.push('-UpdateMapId',ctx.mapId,'-ExpectedPlanPath',ctx.planPath);
   if(!job.cancelRequested){
    let stdout,stderr,launchError;
    try{
     stdout=await open(join(dir,'stdout.log'),'wx');stderr=await open(join(dir,'stderr.log'),'wx');
     // Cancellation can race both file opens. Check again immediately before
     // synchronous spawn; after dispatch only the child's close is authority.
     if(job.cancelRequested){
      await writeFile(cancel,'cancel');
      await save(resultPath,{schema:'ai.native.room_sketch_import.v1',status:'cancelled',
       dispatchAttempted:false,catalogCommitted:false,...boundary});
     }else{
      const spawnOptions={windowsHide:true,shell:false,stdio:['ignore',stdout.fd,stderr.fd]};
      job.dispatchAttempted=true;
      const child=config.launchImporter?config.launchImporter({executablePath:config.powershellPath,args,spawnOptions,
       importerPath:importer,sourcePath:source,reportPath:resultPath,cancelPath:cancel}):spawn(config.powershellPath,args,spawnOptions);
      if(!child||typeof child.once!=='function')throw Error('author_update_launcher_child_required');
      job.childStarted=Number.isSafeInteger(child.pid)&&child.pid>0;
      job.processExitCode=await new Promise(done=>{
       child.once('spawn',()=>{job.childStarted=true;});
       // Node emits close after spawn errors too. Do not settle on error while
       // an owned child or inherited stdio might still be alive.
       child.once('error',error=>{launchError=error;});
       child.once('close',(code,signal)=>{job.childClosed=true;job.processExitSignal=signal??null;done(code);});
      });
      if(launchError&&!job.childStarted)throw launchError;
     }
    }finally{await stdout?.close();await stderr?.close();}
   }
   job.stopConfirmed=!job.childStarted||job.childClosed;
   const result=await read(resultPath);job.result=result;
   if(!result||result.schema!=='ai.native.room_sketch_import.v1'||typeof result.status!=='string')throw Error('author_update_import_receipt_invalid');
   job.catalogCommitted=typeof result.catalogCommitted==='boolean'?result.catalogCommitted:
    ['registered_pending_runtime','committed_report_pending'].includes(result.status)?true:
     ['cancelled','failed','authoring_blocked','needs_authoring_confirmation'].includes(result.status)?false:null;
   job.transactionSettled=!['committed_report_pending','cleanup_failed','report_write_failed'].includes(result.status);
   if(!job.transactionSettled)job.settlementError='author_update_'+result.status;
   if(!['registered_pending_runtime','cancelled','failed','authoring_blocked','needs_authoring_confirmation',
    'committed_report_pending','cleanup_failed','report_write_failed'].includes(result.status)||
    (result.status==='cancelled'&&(result.catalogCommitted===true||result.assetTransactionCleanup?.status==='cleanup_failed'))||
    (result.status==='registered_pending_runtime'&&job.childStarted&&job.processExitCode!==0)){
    job.transactionSettled=false;job.status='unresolved';job.settlementError='author_update_import_receipt_inconsistent';
   }
   if(result.status==='registered_pending_runtime'&&job.status!=='unresolved'){
    const catalog=await read(await safeLocalPath(root,config.catalogPath)),entry=catalog.maps.find(m=>m.id===result.mapId);
    if(!entry)throw Error('登记报告与目录不一致，请查看本次报告。');
    ctx.mapId=entry.id;ctx.planPath=entry.planPath;job.mapId=entry.id;job.status='succeeded';
    job.message='已保存并更新人工启动器；尚未运行物理或玩法测试。';
    // Pin this job's output, not whatever a later catalog update happens to select.
    const output=await safeLocalPath(root,result.outputDirectory);
    await safeLocalPath(output,resolve(root,entry.planPath));
    job.planPath=entry.planPath;
    try{
     const bundle=await read(await safeLocalPath(output,resolve(root,entry.authoringPath??entry.sketchPath)));
     parseMapFile(JSON.stringify(bundle));
     job.feedbackPath=join(dir,'result.map.json');await save(job.feedbackPath,bundle);
    }catch(e){job.feedbackError='地图已登记，但画布反馈不可用：'+e.message;}
   }else if(job.status!=='unresolved'){
    job.status=result.status==='cancelled'?'cancelled':'failed';
    job.message=result.message??result.error??'导入未完成，请查看报告。';
   }
  }catch(e){
   job.stopConfirmed=!job.childStarted||job.childClosed;
   job.transactionSettled=!job.childStarted;
   if(!job.dispatchAttempted||!job.childStarted)job.catalogCommitted=false;
   job.status=job.transactionSettled?'failed':'unresolved';job.message=e.message;
   if(!job.transactionSettled)job.settlementError='author_update_import_receipt_unavailable';
  }finally{
   job.stage=job.status;job.finishedAt=new Date().toISOString();
   await persistFinishedJob(job,ctx);
  }
 }
 const api={configured:!!config,projectRoot:root,
  async start(data){
   if(closing)throw Error('author_update_closing');
   if(!config)throw Error('请从项目人工启动器打开绘图工具，以绑定保存位置。');
   if(!data||Object.keys(data).some(k=>!['document','contextId'].includes(k))||!data.document)throw Error('只接受地图内容和当前地图身份，不接受路径或命令。');
   if(active)throw Error('本项目正在更新地图，请等待当前任务完成或取消。');
   active=true;
   let finishStart;const starting=new Promise(done=>{finishStart=done;});pendingStarts.add(starting);
   try{
    const sketch=parseMapFile(JSON.stringify(data.document));
    const importer=await resolveImporter();
    if(closing)throw Error('author_update_closing');
    // Recreate the ordinary single-file source; do not execute supplied plans.
    const document=createMapFile(sketch),ctx=data.contextId?await context(data.contextId):{id:token(),mapId:null,planPath:null};
    if(closing)throw Error('author_update_closing');
    if(ctx.pendingJobId){
     if(!valid(ctx.pendingJobId))throw Error('上次更新身份无效，不能自动重做。');
     const dir=await safeLocalPath(root,join(base,ctx.id,ctx.pendingJobId));
     let previous,terminal;try{previous=await read(join(dir,'import.report.json'));terminal=await read(await safeLocalPath(root,join(dir,'job.json')));}
     catch{throw Error('上次更新持久终态尚未确认，请先核对停止、事务和回执，不能自动重做。');}
     // An import report can exist before the owned child closes. Never use it
     // alone as restart/cross-updater stop or transaction confirmation.
     if(terminal.id!==ctx.pendingJobId||terminal.contextId!==ctx.id||
      !['succeeded','failed','cancelled'].includes(terminal.status)||typeof terminal.finishedAt!=='string'||
      !Number.isFinite(Date.parse(terminal.finishedAt))||terminal.stopConfirmed!==true||
      terminal.transactionSettled!==true||terminal.receiptSaved!==true||
      terminal.result?.schema!=='ai.native.room_sketch_import.v1'||terminal.result.status!==previous.status)
      throw Error('上次更新持久终态尚未确认，请先核对停止、事务和回执，不能自动重做。');
     if(previous.status==='registered_pending_runtime'){
      if(terminal.status!=='succeeded'||terminal.catalogCommitted!==true)throw Error('上次更新提交终态不一致，不能自动重做。');
      const catalog=await read(await safeLocalPath(root,config.catalogPath)),entry=catalog.maps.find(m=>m.id===previous.mapId);
      if(!entry)throw Error('上次更新目录状态不一致，请重新打开。');
      ctx.mapId=entry.id;ctx.planPath=entry.planPath;
     }else if(!['cancelled','failed','authoring_blocked','needs_authoring_confirmation'].includes(previous.status)||previous.catalogCommitted===true||
      terminal.status!==(previous.status==='cancelled'?'cancelled':'failed')||terminal.catalogCommitted!==false){throw Error('上次更新事务尚未收口，请先核对提交和清理回执，不能自动重做。');}
    }
    if(closing)throw Error('author_update_closing');
    const job={id:token(),contextId:ctx.id,status:'running',stage:'saving',startedAt:new Date().toISOString(),
     dispatchAttempted:false,childStarted:false,childClosed:false,stopConfirmed:false,transactionSettled:false,
     catalogCommitted:null,receiptSaved:false,...boundary};
    jobs.set(job.id,job);tasks.set(job.id,run(job,ctx,document,importer));
    return structuredClone(job);
   }catch(e){active=false;throw e;}
   finally{pendingStarts.delete(starting);finishStart();}
  },
  async poll(id){
   const job=jobFor(id);
   if(job.status==='running')try{const p=await read(join(base,job.contextId,id,'progress.json'));job.stage=p.stage;}catch{}
   return structuredClone(job);
  },
  async cancel(id){
   const job=jobFor(id);if(job.status!=='running')return structuredClone(job);
   job.cancelRequested=true;
   if(job.savedPath)await writeFile(join(dirname(job.savedPath),'cancel.request'),'cancel');
   return structuredClone(job);
  },
  async cancelAndWait(id,waitOptions={}){
   const timeoutMs=settlementTimeout(waitOptions),job=jobFor(id);
   const work=(async()=>{
    try{await api.cancel(id);}catch(e){job.cancelWriteError=e.message;}await tasks.get(id);
    const pending=pendingFinalizations.get(id);if(pending)await persistFinishedJob(job,pending.ctx,pending.terminalStatus,pending.terminalMessage);
   })();
   const settled=await boundedSettlement(work,timeoutMs);
   return settlementView(job,!settled);
  },
  async close(waitOptions={}){
   const timeoutMs=settlementTimeout(waitOptions);closing=true;
   const work=(async()=>{
    // A start awaiting trusted binding/context must observe closing before it
    // registers or dispatches. No job can appear after this barrier resolves.
    const existing=[...jobs.keys()];
    await Promise.allSettled(existing.map(id=>api.cancel(id)));
    await Promise.all([...pendingStarts]);
    await Promise.all([...tasks.values()]);
    // Only confirmed, owned metadata finalizations can be retried here.
    for(const [id,pending]of pendingFinalizations)await persistFinishedJob(jobs.get(id),pending.ctx,pending.terminalStatus,pending.terminalMessage);
   })();
   const settled=await boundedSettlement(work,timeoutMs),owned=[...jobs.values()].map(job=>settlementView(job,!settled));
   const complete=settled&&owned.every(job=>job.settlementStatus==='settled');
   return {status:complete?'closed':'unresolved',stopConfirmed:settled&&owned.every(job=>job.stopConfirmed),
    transactionSettled:complete,catalogCommitted:owned.some(job=>job.catalogCommitted===true)?true:
     owned.some(job=>job.catalogCommitted===null)?null:false,jobs:owned,...boundary};
  },
  async result(id){
   const job=await this.poll(id);
   if(job.status!=='succeeded'||!job.feedbackPath)throw Error(job.feedbackError??'本次任务没有可查看的生成结果。');
   return {jobId:id,mapId:job.mapId,document:await read(await safeLocalPath(root,job.feedbackPath)),...boundary};
  },
  async openPanel(id,{signal,assertDispatch}={}){
   if(assertDispatch!==undefined&&typeof assertDispatch!=='function')throw Error('author_update_panel_dispatch_guard_invalid');
   const assertOpen=()=>{if(closing)throw Error('author_update_closing');signal?.throwIfAborted();assertDispatch?.();};
   assertOpen();
   const job=await this.poll(id);
   assertOpen();
   if(job.status!=='succeeded'||!job.planPath)throw Error('只有成功登记的结果可以定位到人工查看面板。');
   const catalog=await read(await safeLocalPath(root,config.catalogPath));
   const matches=catalog.maps.filter(m=>m.id===job.mapId&&m.planPath===job.planPath);
   if(matches.length!==1)throw Error('此结果已被更新，请保存最新草图或从人工面板查看最新版。');
   if(job.panelRequestedAt&&Date.now()-Date.parse(job.panelRequestedAt)<3000)return {status:'panel_requested',...boundary};
   let panel;
   if(config.panelPath!==undefined)panel=await importerFile(await safeLocalPath(root,config.panelPath));
   else{
    const installed=fileURLToPath(new URL('../Start-AiNativePlayPanel.ps1',import.meta.url));
    try{panel=await importerFile(installed);}catch(e){if(e.code!=='ENOENT')throw e;panel=await importerFile(fileURLToPath(new URL('../AiNativeSdk/Start-AiNativePlayPanel.ps1',import.meta.url)));}
   }
   const requestId=token();
   const stdout=await open(join(dirname(job.savedPath),'panel.stdout.log'),'a'),stderr=await open(join(dirname(job.savedPath),'panel.stderr.log'),'a');
   try{
    // Cancellation/ownership may change across all preceding filesystem awaits.
    // Fence the actual external dispatch; a panel already opened stays human-owned.
    assertOpen();
    const child=spawn(config.powershellPath,['-NoProfile','-NonInteractive','-File',panel,'-ProjectRoot',root,'-CatalogPath',config.catalogPath,'-SelectMapId',job.mapId,'-ExpectedPlanPath',job.planPath,'-SelectionRequestId',requestId],{windowsHide:true,shell:false,stdio:['ignore',stdout.fd,stderr.fd]});
    await new Promise((done,reject)=>{child.once('spawn',done);child.once('error',reject);});child.unref();
   }finally{await stdout.close();await stderr.close();}
   job.panelRequestedAt=new Date().toISOString();
   for(let attempt=0;attempt<30;attempt++){
    try{
     const receipt=await read(await safeLocalPath(root,join(base,'PanelSelection',requestId+'.receipt.json')));
     if(receipt.status==='selected'&&receipt.mapId===job.mapId&&receipt.planPath===job.planPath)return {status:'panel_selected',message:'人工面板已选中本次地图；请选择人工进入或可见构造。未自动启动游戏。',...boundary};
    }catch(e){if(e.code!=='ENOENT')throw e;}
    await new Promise(done=>setTimeout(done,200));
   }
   return {status:'panel_selection_pending',message:'地图已生成，但尚未收到人工面板的选择确认。若旧版面板仍开着，请关闭后再点；若正在试玩，请先结束该会话。未自动停止任何窗口或启动游戏。',...boundary};
  }
 };return api;
}
