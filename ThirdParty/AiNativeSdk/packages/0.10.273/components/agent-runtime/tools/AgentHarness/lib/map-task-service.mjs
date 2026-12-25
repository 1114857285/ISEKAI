// One private application connection owns one map task/session. This direct
// product workflow is not an LLM, chat loop, or a replacement for the adapters.
import {randomBytes} from 'node:crypto';
import {isMapProductAdapter} from './map-product-adapter.mjs';

const token=()=>randomBytes(16).toString('hex');
const services=new WeakMap();
export const isMapTaskService=service=>services.has(service);
// Application-only composition check. A copied API or another adapter cannot
// claim the service's private map owner; neither owner nor adapter is exposed.
export const isMapTaskServiceForAdapter=(service,adapter)=>services.get(service)?.adapter===adapter&&isMapProductAdapter(adapter);
const stoppedDraft=receipt=>!!(receipt&&receipt.stopConfirmed===true&&receipt.transactionSettled===true&&receipt.receiptSaved===true);
const stoppedNative=receipt=>!receipt||receipt.stopConfirmed===true&&receipt.transactionSettled===true&&receipt.nativeZeroResidueVerified===true;
const pendingTerminalCodes=new Set(['map_product_registered_pending_runtime','map_product_cancelled','map_product_failed','map_product_authoring_blocked','map_product_needs_authoring_confirmation']);
const receiptPending=receipt=>receipt?.status==='unresolved'&&receipt.stopConfirmed===true&&receipt.transactionSettled===true&&receipt.receiptSaved===false&&pendingTerminalCodes.has(receipt.errorCode);
const messages={idle:'请选择已保存的草图；本入口直接使用共享生成器，不调用模型。',preparing:'正在核对并提交当前草图。',
  generating:'共享生成器正在准备地图；此时尚未启动可见构造。',draft_ready:'当前草图已登记，可启动独立可见构造，或打开人工查看面板。',
  preview_starting:'正在启动当前地图的独立可见构造。',preview_ready:'当前地图的独立构造画面已就绪；未自动移动角色。',
  stopping:'正在停止派发，等待导入及原生 Session 清理收口。',stopped:'导入和所属构造已停止；已打开的人工面板仍由你控制。',
  failed:'本次任务失败，不会把上一张成功地图当作本次成果。',unresolved:'停止或事务尚未确认；禁止新任务与人工打开，可以重试停止或关闭。',closed:'地图任务连接已安全关闭。'};
function argumentsFor(input,allowed=[],required=[]){
  if(!input||typeof input!=='object'||Array.isArray(input)||Object.keys(input).some(key=>!allowed.includes(key))||required.some(key=>!Object.hasOwn(input,key)))throw Error('map_task_arguments_invalid');
}
function detail(error){return (error?.message??String(error)).replace(/(?:[A-Za-z]:[\\/]|\\\\)[^\s"'<>]*/g,'[本地路径]')
  .replace(/(?:^|\s)\/(?:[^\s"'<>]+\/)[^\s"'<>]*/g,' [本地路径]').slice(0,1200);}
function errorCode(error,fallback){const text=error?.message;return typeof text==='string'&&/^[a-z][a-z0-9_]{1,127}$/.test(text)?text:fallback;}

export function createMapTaskService({adapter,sessionId:ownedSessionId,closeAdapter=true}={}){
  if(!isMapProductAdapter(adapter))throw Error('map_task_trusted_adapter_required');
  if(ownedSessionId!==undefined&&(typeof ownedSessionId!=='string'||!/^[a-zA-Z0-9][a-zA-Z0-9_.:-]{0,127}$/.test(ownedSessionId)))throw Error('map_task_owner_invalid');
  if(typeof closeAdapter!=='boolean')throw Error('map_task_adapter_ownership_invalid');
  const sessionId=ownedSessionId??'map-task-'+token();
  let current=null,lastSuccessful=null,blocked=false,closing=false,closed=false,stopWork=null,closeWork=null,dispatchEpoch=0;
  function readyDraft(){return !!(current&&!current.failed&&current.draft?.status==='draft_registered'&&stoppedDraft(current.draft));}
  function nativeActive(){return !!(current&&(current.operation==='preview'||!stoppedNative(current.native)));}
  function busy(){return !!(current&&(current.operation!==null||current.draft?.status==='running'||current.draft&&!stoppedDraft(current.draft)||nativeActive()));}
  function phase(){
    if(closed)return 'closed';if(blocked||current?.native?.status==='unresolved')return 'unresolved';
    if(receiptPending(current?.draft))return current.draft.errorCode==='map_product_registered_pending_runtime'?'preparing':current.draft.errorCode==='map_product_cancelled'?'stopping':'failed';
    if(current?.draft?.status==='unresolved')return 'unresolved';
    if(!current)return 'idle';if(current.operation==='stop')return 'stopping';
    if(current.operation==='prepare')return 'preparing';if(current.operation==='preview')return 'preview_starting';
    if(current.failed||current.draft?.status==='failed'||current.native?.status==='failed')return 'failed';
    if(current.native?.status==='ready')return 'preview_ready';
    if(current.native&&!stoppedNative(current.native))return current.native.status==='stopping'?'stopping':'preview_starting';
    if(current.draft?.status==='running')return 'generating';
    if(current.stopped||current.draft?.status==='cancelled')return 'stopped';
    return readyDraft()?'draft_ready':'preparing';
  }
  function snapshot(){
    const value=phase(),canPrepare=!closing&&!blocked&&!busy();
    const canInspect=!closing&&!blocked&&readyDraft()&&!busy();
    const stopConfirmed=closed||(!current)||(!current.operation&&(!current.draft||stoppedDraft(current.draft))&&stoppedNative(current.native)&&!blocked);
    return {schema:'ai.native.map_task_status.v1',taskId:current?.taskId??null,phase:value,
      message:current?.operation==='manual'?'正在定位本次地图的人工查看面板；不会自动进入游戏。':messages[value],
      draft:current?.draft??null,native:current?.native??null,
      buttons:{prepare:canPrepare,updateCurrent:canPrepare&&lastSuccessful!==null,
        preview:canInspect&&adapter.supportsNativePreview===true,stop:!closed&&(blocked||busy()||current?.operation==='stop'),
        manual:canInspect&&adapter.supportsNativePreview===true},
      previousSuccessfulMapRetained:lastSuccessful!==null&&current?.taskId!==lastSuccessful.taskId,
      errorCode:current?.errorCode??null,errorDetail:current?.errorDetail??null,
      ...(current?.manualReceipt?{manualReceipt:current.manualReceipt}:{}),
      editorPropertiesAvailable:!closing&&!blocked&&adapter.supportsEditorProperties===true&&readyDraft()&&current.operation===null&&current.native?.status==='ready',
      stopConfirmed,transactionSettled:stopConfirmed,generationLlmCalls:0,
      runtimeVerified:false,actorPlaytestAuthorized:false,productionSceneModified:false,humanAcceptanceVerified:false};
  }
  function fail(record,error){
    record.failed=true;record.errorCode=errorCode(error,'map_task_operation_failed');record.errorDetail=detail(error);
    if(/(?:unresolved|unconfirmed)/.test(record.errorCode))blocked=true;
  }
  function acceptDraft(record,receipt){
    record.draft=receipt;
    if(receiptPending(receipt)){
      record.receiptPendingSince??=Date.now();
      // The adapter writes the confirmed terminal outcome before its durable
      // context receipt. Wait briefly, never use the map or start another task.
      if(Date.now()-record.receiptPendingSince>5000){blocked=true;record.errorCode='map_task_receipt_persistence_unconfirmed';record.errorDetail='导入已结束，但持久化回执超过五秒尚未确认，请重试停止。';}
    }else{record.receiptPendingSince=null;if(receipt.status==='unresolved')blocked=true;}
    if(receipt.status==='failed'){record.failed=true;record.errorCode=receipt.errorCode??'map_task_generation_failed';record.errorDetail=receipt.errorDetail??receipt.message;}
    if(receipt.status==='draft_registered'&&stoppedDraft(receipt))lastSuccessful={taskId:record.taskId,targetId:receipt.targetId,mapId:receipt.mapId};
  }
  async function refresh(record=current){
    if(!record)return;
    try{
      if(record.draft?.jobId){const draft=await adapter.poll({jobId:record.draft.jobId},{sessionId});if(record!==current)return;acceptDraft(record,draft);}
      if(record.native?.jobId){const nativeJobId=record.native.jobId;
        const native=await adapter.previewStatus({jobId:nativeJobId},{sessionId});if(record!==current||record.native?.jobId!==nativeJobId)return;record.native=native;
        if(record.native.status==='unresolved')blocked=true;
        if(record.native.status==='failed'){record.failed=true;record.errorCode=record.native.errorCode??'map_task_preview_failed';record.errorDetail=record.native.errorDetail??record.native.message;}}
    }catch(error){if(record===current)fail(record,error);}
  }
  function active(){if(closing||closed)throw Error('map_task_connection_closing');if(blocked)throw Error('map_task_settlement_unresolved');}
  function currentDispatch(epoch){if(epoch!==dispatchEpoch)throw Error('map_task_dispatch_sealed');}
  async function settle(record,permanent=false){
    if(record){record.cancelRequested=true;record.controller.abort(new DOMException('Map task stopped','AbortError'));}
    const receipt=await (permanent?adapter.closeSession(sessionId):adapter.cancelSession(sessionId));
    if(receipt?.stopConfirmed!==true||receipt?.transactionSettled!==true)throw Error('map_task_settlement_unresolved');
    if(record)await Promise.allSettled([record.prepareWork,record.previewWork,record.manualWork,record.propertyWork].filter(Boolean));
    await refresh(record);
    if(record?.draft&&!stoppedDraft(record.draft)||!stoppedNative(record?.native))throw Error('map_task_settlement_unresolved');
    return receipt;
  }
  const api={projectRoot:adapter.projectRoot,deploymentBinding:adapter.deploymentBinding,executionMode:adapter.executionMode,
    supportsEditorProperties:adapter.supportsEditorProperties===true,
    supportsEditorMaterials:adapter.supportsEditorMaterials===true,
    supportsEditorSurfaceObservations:adapter.supportsEditorSurfaceObservations===true,
    async prepare(input){
      argumentsFor(input,['document','updateCurrent'],['document']);
      if(input.updateCurrent!==undefined&&typeof input.updateCurrent!=='boolean')throw Error('map_task_update_current_invalid');
      active();const epoch=dispatchEpoch;await refresh();active();currentDispatch(epoch);if(busy())throw Error('map_task_current_task_busy');
      if(input.updateCurrent===true&&!lastSuccessful)throw Error('map_task_update_target_not_available');
      // Synchronous acceptance creates ownership before the first adapter await.
      const record={taskId:token(),controller:new AbortController(),operation:'prepare',draft:null,native:null,
        failed:false,stopped:false,cancelRequested:false,errorCode:null,errorDetail:null};
      dispatchEpoch++;current=record;
      record.prepareWork=Promise.resolve().then(async()=>{
        record.controller.signal.throwIfAborted();
        if(current!==record||closing||blocked)throw Error('map_task_dispatch_sealed');
        const receipt=await adapter.start({document:input.document,...(input.updateCurrent?{targetId:lastSuccessful.targetId}:{})},
          {sessionId,signal:record.controller.signal,projectRoot:adapter.projectRoot});
        acceptDraft(record,receipt);
      }).catch(error=>{if(record.cancelRequested||record.controller.signal.aborted){record.stopped=true;}
        else fail(record,error);}).finally(()=>{if(record.operation==='prepare')record.operation=null;});
      return snapshot();
    },
    async status(input={}){argumentsFor(input);await refresh();return snapshot();},
    // Trusted capture seam; deliberately absent from dispatchMapTask. The map
    // owner may differ from an Agent dialogue ID when GUI and Agent share this
    // same service. Never accept either owner/job selectors from a caller.
    async describeOwnedPreview(input={}){
      argumentsFor(input);active();const epoch=dispatchEpoch;await refresh();active();currentDispatch(epoch);
      if(!current?.native?.jobId||adapter.supportsNativePreview!==true)throw Error('map_task_preview_not_available');
      return adapter.describeOwnedPreview({jobId:current.native.jobId},{sessionId});
    },
    // Application-only property seam. Agent reference ownership is handled by
    // the client, while the underlying Native job uses this task's private owner.
    async requestEditorProperty(input,{signal,expectedPreviewJobId}={}){
      argumentsFor(input,['operation','observation','changes','expectedSurfaceType'],['operation']);
      if(!['list','set','list_materials','set_material','observe_surfaces'].includes(input.operation))throw Error('editor_property_arguments_invalid');
      if(input.operation!=='set_material'&&input.expectedSurfaceType!==undefined)throw Error('editor_property_arguments_invalid');
      if(['list_materials','set_material'].includes(input.operation)&&adapter.supportsEditorMaterials!==true)throw Error('editor_material_not_installed');
      if(input.operation==='observe_surfaces'&&adapter.supportsEditorSurfaceObservations!==true)throw Error('editor_surface_observation_not_installed');
      if(input.operation==='observe_surfaces'&&(input.observation!==undefined||input.changes!==undefined))throw Error('editor_property_arguments_invalid');
      signal?.throwIfAborted();active();const epoch=dispatchEpoch;await refresh();signal?.throwIfAborted();active();currentDispatch(epoch);
      if(adapter.supportsEditorProperties!==true)throw Error('editor_property_not_installed');
      if(!readyDraft()||current.operation!==null||current.native?.status!=='ready')throw Error('editor_property_preview_not_ready');
      if(expectedPreviewJobId!==undefined&&expectedPreviewJobId!==current.native.jobId)throw Error('editor_property_preview_binding_changed');
      dispatchEpoch++;const record=current;record.operation='editor_property';
      record.propertyWork=Promise.resolve().then(()=>{
        signal?.throwIfAborted();record.controller.signal.throwIfAborted();
        if(current!==record||closing||blocked||record.cancelRequested)throw Error('editor_property_dispatch_sealed');
        return adapter.requestEditorProperty({jobId:record.native.jobId,...input},{sessionId,signal:signal??record.controller.signal});
      });
      try{return {...await record.propertyWork,previewJobId:record.native.jobId};}
      catch(error){if(/(?:unresolved|unconfirmed)/.test(error?.message??''))fail(record,error);throw error;}
      finally{if(record.operation==='editor_property')record.operation=null;}
    },
    async preview(input={}){
      argumentsFor(input);active();const epoch=dispatchEpoch;await refresh();active();currentDispatch(epoch);
      if(!readyDraft()||busy()||adapter.supportsNativePreview!==true)throw Error('map_task_current_result_not_available');
      dispatchEpoch++;const record=current;record.operation='preview';record.native=null;record.stopped=false;record.cancelRequested=false;record.manualReceipt=null;record.controller=new AbortController();
      record.previewWork=Promise.resolve().then(async()=>{
        record.controller.signal.throwIfAborted();if(closing||blocked||current!==record)throw Error('map_task_dispatch_sealed');
        record.native=await adapter.startPreview({draftJobId:record.draft.jobId},{sessionId,signal:record.controller.signal,projectRoot:adapter.projectRoot});
        if(record.native.status==='unresolved')blocked=true;
        if(record.native.status==='failed'){record.failed=true;record.errorCode=record.native.errorCode;record.errorDetail=record.native.errorDetail;}
      }).catch(error=>{if(record.cancelRequested||record.controller.signal.aborted)record.stopped=true;else fail(record,error);})
        .finally(()=>{if(record.operation==='preview')record.operation=null;});
      return snapshot();
    },
    stop(input={}){
      argumentsFor(input);if(closed)return Promise.resolve(snapshot());if(stopWork)return stopWork;
      dispatchEpoch++;
      const record=current;if(record){record.operation='stop';record.cancelRequested=true;record.controller.abort(new DOMException('Map task stopped','AbortError'));}
      // Seal before an unawaited adapter.start/startPreview can resolve.
      stopWork=settle(record).then(()=>{blocked=false;if(record){record.stopped=true;record.operation=null;}return snapshot();},error=>{
        blocked=true;if(record){record.operation=null;record.errorCode='map_task_settlement_unresolved';record.errorDetail=detail(error);}throw Error('map_task_settlement_unresolved');
      }).finally(()=>{stopWork=null;});return stopWork;
    },
    async manual(input={}){
      argumentsFor(input);active();const epoch=dispatchEpoch;await refresh();active();currentDispatch(epoch);
      if(!readyDraft()||busy()||adapter.supportsNativePreview!==true)throw Error('map_task_current_result_not_available');
      dispatchEpoch++;const record=current;record.operation='manual';record.controller=new AbortController();
      record.manualWork=adapter.openManualPanel({draftJobId:record.draft.jobId},{sessionId,signal:record.controller.signal});
      try{const receipt=await record.manualWork;if(!record.controller.signal.aborted)record.manualReceipt=receipt;return snapshot();}
      catch(error){fail(record,error);throw Error(errorCode(error,'map_task_manual_open_failed'));}
      finally{if(record.operation==='manual')record.operation=null;}
    },
    close(){
      if(closed)return Promise.resolve(snapshot());if(closeWork)return closeWork;dispatchEpoch++;closing=true;blocked=true;
      const record=current;if(record){record.operation='stop';record.cancelRequested=true;record.controller.abort(new DOMException('Map task closed','AbortError'));}
      closeWork=(async()=>{
        await settle(record,true);
        if(closeAdapter){const receipt=await adapter.close();
          if(receipt?.stopConfirmed!==true||receipt?.transactionSettled!==true)throw Error('map_task_close_unresolved');}
        closed=true;blocked=false;if(record)record.operation=null;return snapshot();
      })().catch(error=>{blocked=true;if(record){record.operation=null;record.errorCode='map_task_close_unresolved';record.errorDetail=detail(error);}throw Error('map_task_close_unresolved');})
        .finally(()=>{closeWork=null;});return closeWork;
    },
  };
  Object.freeze(api);services.set(api,{adapter,sessionId});return api;
}

const methods=new Set(['task.prepare','task.status','task.preview','task.stop','task.manual','shutdown']);
export async function dispatchMapTask(service,request){
  if(!request||request.jsonrpc!=='2.0'||!methods.has(request.method)||!(typeof request.id==='string'||Number.isSafeInteger(request.id))||
    Object.keys(request).some(key=>!['jsonrpc','id','method','params'].includes(key)))throw Error('map_task_protocol_request_invalid');
  const params=request.params??{};
  argumentsFor(params,request.method==='task.prepare'?['document','updateCurrent']:[],request.method==='task.prepare'?['document']:[]);
  switch(request.method){
    case 'task.prepare':return service.prepare(params);case 'task.status':return service.status(params);
    case 'task.preview':return service.preview(params);case 'task.stop':return service.stop(params);
    case 'task.manual':return service.manual(params);case 'shutdown':return service.close();
  }
}
