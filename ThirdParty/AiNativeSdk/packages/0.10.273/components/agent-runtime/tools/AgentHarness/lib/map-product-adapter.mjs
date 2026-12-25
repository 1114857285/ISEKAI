// Host-owned authoring and optional controlled Native preview, never a shell.
// Each adapter owns its updater and visible jobs; other services own theirs.
import {randomBytes,createHash} from 'node:crypto';
import {isAbsolute,resolve} from 'node:path';
import {readFile} from 'node:fs/promises';
import {createAuthorUpdater,safeLocalPath} from '../../RoomSketch/author-update.mjs';
import {parseMapFile,createMapFile} from '../../RoomSketch/files.mjs';
import {createMapNativePreviewAdapter} from './map-native-preview.mjs';
import {getInstalledRoomEvaluationBinding} from './map-room-evaluation-binding.mjs';
import {sanitizeMapGeneratorDiagnostic} from './map-room-evaluation.mjs';
import {createRoomProposalStore} from './room-proposal-storage.mjs';

const installed = new WeakSet();
const token = () => randomBytes(16).toString('hex');
const identity = value => typeof value==='string' && /^[a-zA-Z0-9][a-zA-Z0-9_.:-]{0,127}$/.test(value);
const opaque = value => typeof value==='string' && /^[a-f0-9]{32}$/.test(value);
const boundary = Object.freeze({runtimeVerified:false,actorPlaytestAuthorized:false,
  productionSceneModified:false,gameStarted:false,liveMutationAvailable:false});
const statusMessages = {
  running:'正在使用共享生成器准备地图；尚未启动游戏。',
  draft_registered:'草图已生成并登记；仍需原生安全检查和人工查看。',
  cancelled:'共享导入已停止，事务和回执已收口。',
  failed:'地图准备失败；原生测试未启动，请检查草图或生成阶段。',
  unresolved:'停止或事务结果尚未确认，不能自动重做或声称已回滚。',
};
const freeze = value => {Object.freeze(value);for(const v of Object.values(value))if(v&&typeof v==='object')freeze(v);return value;};
function args(value,allowed,required) {
  if(!value||typeof value!=='object'||Array.isArray(value)||Object.keys(value).some(k=>!allowed.includes(k))||required.some(k=>!Object.hasOwn(value,k)))throw Error('map_product_arguments_invalid');
}
function timeout(value) {
  if(!Number.isSafeInteger(value)||value<1||value>600_000)throw Error('map_product_settlement_timeout_invalid');
  return value;
}
async function bounded(work,timeoutMs) {
  let timer;
  const expiry=new Promise((_,reject)=>{timer=setTimeout(()=>reject(Error('map_product_settlement_unresolved')),timeoutMs);});
  try{return await Promise.race([work,expiry]);}finally{clearTimeout(timer);}
}
export const isMapProductAdapter = adapter => installed.has(adapter);

export function createMapProductAdapter({authorUpdate,documentDirectory=null,maxJobs=128,settlementTimeoutMs=30_000,nativePreview}={}) {
  if(!authorUpdate||typeof authorUpdate.projectRoot!=='string'||!isAbsolute(authorUpdate.projectRoot)||typeof authorUpdate.catalogPath!=='string'||!authorUpdate.catalogPath)throw Error('map_product_trusted_binding_required');
  if(!Number.isSafeInteger(maxJobs)||maxJobs<1||maxJobs>1024)throw Error('map_product_job_budget_invalid');
  timeout(settlementTimeoutMs);
  const updater=createAuthorUpdater({authorUpdate},documentDirectory);
  const jobs=new Map(),targets=new Map(),pending=new Set(),blocked=new Set(),closedSessions=new Set(),settlements=new Map();
  let closing=false;
  const root=resolve(authorUpdate.projectRoot),catalogPath=resolve(root,authorUpdate.catalogPath);
  const roomProposals=createRoomProposalStore(root);
  if(nativePreview!==undefined&&(!nativePreview||typeof nativePreview!=='object'||Array.isArray(nativePreview)||
    Object.keys(nativePreview).some(key=>!['projectRoot','catalogPath','panelJobPath','controlDirectoryRoot','powershellPath','settlementTimeoutMs','maxJobs','enableEditorProperties','enableEditorMaterials','enableEditorSurfaceObservations','fixtureRunner'].includes(key))||
    resolve(nativePreview.projectRoot??'').toLowerCase()!==root.toLowerCase()||
    resolve(root,nativePreview.catalogPath??'').toLowerCase()!==catalogPath.toLowerCase()))throw Error('map_product_native_binding_mismatch');
  const native=nativePreview===undefined?null:createMapNativePreviewAdapter({...nativePreview,
    resolveDraftBinding:async({draftJobId,sessionId})=>{
      owned(draftJobId,sessionId);
      const raw=await requireSettled(await updater.poll(draftJobId));
      if(raw.status!=='succeeded'||!raw.mapId||!raw.planPath)throw Error('map_product_result_not_ready');
      const catalog=JSON.parse((await readFile(await safeLocalPath(root,catalogPath),'utf8')).replace(/^\uFEFF/,''));
      const matches=catalog.maps.filter(map=>map.id===raw.mapId&&map.planPath===raw.planPath);
      if(matches.length!==1)throw Error('map_product_native_source_stale');
      const planPath=await safeLocalPath(root,raw.planPath);
      return {mapId:raw.mapId,planPath,planSha256:createHash('sha256').update(await readFile(planPath)).digest('hex')};
    }});
  const deploymentBinding=createHash('sha256').update(JSON.stringify({projectRoot:resolve(authorUpdate.projectRoot),
    catalogPath:resolve(authorUpdate.projectRoot,authorUpdate.catalogPath),policy:'offline-draft-owned-v1',maxJobs,settlementTimeoutMs,
    ...(native?{nativePreviewBinding:native.deploymentBinding}:{})})).digest('hex');
  function owner(sessionId) {if(!identity(sessionId))throw Error('map_product_session_invalid');return sessionId;}
  function active(sessionId) {owner(sessionId);if(closing||closedSessions.has(sessionId)||blocked.has(sessionId))throw Error('map_product_scope_closing');}
  function owned(jobId,sessionId) {
    owner(sessionId);const job=jobs.get(jobId);
    if(!opaque(jobId)||!job||job.sessionId!==sessionId)throw Error('map_product_job_not_owned');
    return job;
  }
  function proposalOperation(method,input,{sessionId,signal}={}) {
    active(sessionId);signal?.throwIfAborted();
    const item={sessionId,cancelRequested:false};
    const assertActive=()=>{active(sessionId);signal?.throwIfAborted();if(item.cancelRequested)throw new DOMException('Room proposal cancelled','AbortError');};
    item.task=Promise.resolve().then(async()=>{assertActive();const receipt=await roomProposals[method](input,{assertActive});assertActive();return receipt;});
    pending.add(item);return item.task.finally(()=>pending.delete(item));
  }
  function publicJob(raw,record) {
    const unsettled=raw.status==='unresolved'||raw.settlementStatus==='unresolved'||
      (raw.finishedAt && (!raw.stopConfirmed||!raw.transactionSettled||!raw.receiptSaved));
    const status=unsettled?'unresolved':raw.status==='succeeded'?'draft_registered':
      ['running','cancelled','failed'].includes(raw.status)?raw.status:'unresolved';
    const stage=typeof raw.stage==='string'&&/^[a-zA-Z0-9_-]{1,64}$/.test(raw.stage)?raw.stage:'unknown';
    const hash=value=>typeof value==='string'&&/^[a-f0-9]{64}$/i.test(value)?value.toLowerCase():null;
    const errorCode=typeof raw.settlementError==='string'&&/^[a-zA-Z0-9_]{1,128}$/.test(raw.settlementError)?raw.settlementError:
      ['failed','unresolved'].includes(status)?'map_product_'+(raw.result?.status&&/^[a-z_]{1,64}$/.test(raw.result.status)?raw.result.status:status):null;
    const rawDetail=raw.result?.error??raw.result?.message??raw.message;
    const detail=['failed','unresolved'].includes(status)&&typeof rawDetail==='string'?sanitizeMapGeneratorDiagnostic(rawDetail):null;
    return {schema:'ai.native.agent_map_job.v1',jobId:record.jobId,targetId:record.targetId,status,stage,
      message:statusMessages[status],startedAt:raw.startedAt??null,finishedAt:raw.finishedAt??null,
      cancelRequested:raw.cancelRequested===true,stopConfirmed:raw.stopConfirmed===true,
      transactionSettled:raw.transactionSettled===true,receiptSaved:raw.receiptSaved===true,
      catalogCommitted:typeof raw.catalogCommitted==='boolean'?raw.catalogCommitted:null,
      mapId:typeof raw.mapId==='string'?raw.mapId:null,
      hashes:{source:hash(raw.result?.sourceSha256),catalog:hash(raw.result?.catalogSha256)},
      errorCode,errorDetail:detail,resultDocumentAvailable:status==='draft_registered'&&typeof raw.feedbackPath==='string',
      generationLlmCalls:0,...boundary};
  }
  async function requireSettled(raw) {
    if(raw.status==='unresolved'||raw.stopConfirmed!==true||raw.transactionSettled!==true||raw.receiptSaved!==true)throw Error('map_product_settlement_unresolved');
    return raw;
  }
  function settleSession(sessionId,permanent) {
    owner(sessionId);if(permanent)closedSessions.add(sessionId);blocked.add(sessionId);
    if(settlements.has(sessionId))return settlements.get(sessionId);
    // Seal/drain the native scope before pending authoring can finish. A local
    // Abort does not establish that an external Construction Host has stopped.
    const nativeSettlement=native?(permanent?native.closeSession(sessionId):native.cancelSession(sessionId)):Promise.resolve(null);
    nativeSettlement.catch(()=>{});
    const ownedPending=[...pending].filter(item=>item.sessionId===sessionId);
    for(const item of ownedPending)item.cancelRequested=true;
    const work=(async()=>{
      await Promise.allSettled(ownedPending.map(item=>item.task));
      const records=[...jobs.values()].filter(item=>item.sessionId===sessionId);
      const outcomes=await Promise.allSettled(records.map(async item=>requireSettled(await updater.cancelAndWait(item.jobId,{timeoutMs:settlementTimeoutMs}))));
      const nativeReceipt=await nativeSettlement;
      if(nativeReceipt&&(nativeReceipt.stopConfirmed!==true||nativeReceipt.transactionSettled!==true))throw Error('map_product_native_settlement_unresolved');
      if(outcomes.some(outcome=>outcome.status==='rejected'))throw Error('map_product_settlement_unresolved');
      return {status:closedSessions.has(sessionId)?'closed':'quiescent',stopConfirmed:true,transactionSettled:true,...boundary};
    })();
    const settlement=bounded(work,settlementTimeoutMs).then(receipt=>{blocked.delete(sessionId);return receipt;})
      .finally(()=>settlements.delete(sessionId));
    // On failure the scope remains blocked and owned jobs remain queryable.
    settlements.set(sessionId,settlement);return settlement;
  }
  const api={deploymentBinding,projectRoot:resolve(authorUpdate.projectRoot),supportsNativePreview:native!==null,
    supportsEditorProperties:native?.supportsEditorProperties===true,executionMode:native?.executionMode??'offline_draft',
    supportsEditorMaterials:native?.supportsEditorMaterials===true,
    supportsEditorSurfaceObservations:native?.supportsEditorSurfaceObservations===true,
    // Creation and same-source recovery are host seams, never model tools.
    saveRoomDesignProposal:(input,execution)=>proposalOperation('save',input,execution),
    listRoomDesignProposals:(input,execution)=>proposalOperation('list',input,execution),
    async getRoomEvaluationBinding(){
      const binding=await getInstalledRoomEvaluationBinding(root);
      if(!binding)return null;
      if(authorUpdate.launchImporter||!authorUpdate.importerPath)return null;
      const expected=resolve(binding.compilePath,'../../Import-AiNativeRoomSketch.ps1');
      if(resolve(root,authorUpdate.importerPath).toLowerCase()!==expected.toLowerCase())throw Error('map_room_evaluation_binding_importer_mismatch');
      return binding;
    },
    // Host-only capability grants; these methods are never model tool schemas.
    grantUpdateTarget({sessionId,contextId}) {
      active(sessionId);if(!opaque(contextId))throw Error('map_product_target_invalid');
      if(targets.size>=maxJobs)throw Error('map_product_target_budget_exceeded');
      const targetId=token();targets.set(targetId,{sessionId,contextId});return {targetId};
    },
    async start(input,{sessionId,signal,projectRoot}={}) {
      args(input,['document','targetId'],['document']);active(sessionId);signal?.throwIfAborted();
      if(native?.hasActiveSession(sessionId))throw Error('map_product_native_preview_must_stop_before_update');
      if(projectRoot!==undefined&&(typeof projectRoot!=='string'||resolve(projectRoot).toLowerCase()!==api.projectRoot.toLowerCase()))throw Error('map_product_project_binding_mismatch');
      if(jobs.size+pending.size>=maxJobs)throw Error('map_product_job_budget_exceeded');
      const encoded=JSON.stringify(input.document);if(typeof encoded!=='string'||Buffer.byteLength(encoded)>2_000_000)throw Error('map_product_document_budget_exceeded');
      const document=createMapFile(parseMapFile(encoded)); // Never execute a supplied derived plan.
      const target=input.targetId===undefined?null:targets.get(input.targetId);
      if(input.targetId!==undefined&&(!opaque(input.targetId)||!target||target.sessionId!==sessionId))throw Error('map_product_target_not_owned');
      const item={sessionId,cancelRequested:false};
      const onAbort=()=>{item.cancelRequested=true;};signal?.addEventListener('abort',onAbort,{once:true});
      // Register synchronously before the first await so lifecycle close owns
      // even a start blocked on the trusted importer/context lookup.
      item.task=Promise.resolve().then(async()=>{
        active(sessionId);signal?.throwIfAborted();
        const raw=await updater.start({document,...(target?{contextId:target.contextId}:{})});
        const targetId=input.targetId??token();
        const record={jobId:raw.id,sessionId,targetId};jobs.set(raw.id,record);
        targets.set(targetId,{sessionId,contextId:raw.contextId});
        if(item.cancelRequested||signal?.aborted||closing||closedSessions.has(sessionId)||blocked.has(sessionId)) {
          await requireSettled(await updater.cancelAndWait(raw.id,{timeoutMs:settlementTimeoutMs}));
          throw new DOMException('Map draft start cancelled','AbortError');
        }
        return publicJob(raw,record);
      });
      pending.add(item);
      try{return await item.task;}finally{pending.delete(item);signal?.removeEventListener('abort',onAbort);}
    },
    async poll({jobId},{sessionId}={}) {const record=owned(jobId,sessionId);return publicJob(await updater.poll(jobId),record);},
    async result({jobId},{sessionId}={}) {
      const record=owned(jobId,sessionId),raw=await updater.poll(jobId),receipt=publicJob(raw,record);
      if(receipt.status!=='draft_registered'||!receipt.stopConfirmed||!receipt.transactionSettled||!receipt.receiptSaved)throw Error('map_product_result_not_ready');
      const result=await updater.result(jobId);
      // Source feedback only. Native results/private scripts/paths are not
      // returned to the model, nor is an offline plan a Runtime proof.
      return {...receipt,document:createMapFile(parseMapFile(JSON.stringify(result.document)))};
    },
    async cancel({jobId},{sessionId}={}) {
      const record=owned(jobId,sessionId);
      return publicJob(await updater.cancelAndWait(jobId,{timeoutMs:settlementTimeoutMs}),record);
    },
    async startPreview(input,execution={}) {
      args(input,['draftJobId'],['draftJobId']);active(execution.sessionId);
      if(!native)throw Error('map_product_native_preview_not_installed');
      return native.start(input,execution);
    },
    async previewStatus(input,execution={}) {
      if(!native)throw Error('map_product_native_preview_not_installed');
      return native.poll(input,execution);
    },
    async stopPreview(input,execution={}) {
      if(!native)throw Error('map_product_native_preview_not_installed');
      return native.cancel(input,execution);
    },
    async requestEditorProperty(input,execution={}) {
      active(execution.sessionId);
      if(native?.supportsEditorProperties!==true)throw Error('editor_property_not_installed');
      return native.requestEditorProperty(input,execution);
    },
    async openManualPanel(input,{sessionId,signal}={}) {
      args(input,['draftJobId'],['draftJobId']);active(sessionId);signal?.throwIfAborted();
      if(!native)throw Error('map_product_native_preview_not_installed');
      owned(input.draftJobId,sessionId);
      if(native.hasActiveSession(sessionId))throw Error('map_product_native_preview_must_stop_before_manual_panel');
      await requireSettled(await updater.poll(input.draftJobId));
      const assertDispatch=()=>{
        active(sessionId);signal?.throwIfAborted();
        if(native.hasActiveSession(sessionId))throw Error('map_product_native_preview_must_stop_before_manual_panel');
      };
      assertDispatch();
      return updater.openPanel(input.draftJobId,{signal,assertDispatch});
    },
    // Host-only evidence access; not an Agent tool or a model supplied path.
    describeOwnedPreview: (input,execution)=>{
      if(!native)throw Error('map_product_native_preview_not_installed');
      return native.describeOwnedJob(input,execution);
    },
    cancelSession:sessionId=>settleSession(sessionId,false),
    closeSession:sessionId=>settleSession(sessionId,true),
    async close() {
      closing=true;for(const item of pending)item.cancelRequested=true;
      // Seal the shared updater immediately, before any pending context lookup
      // can finish. The whole closure, not only child settlement, is bounded.
      const closingUpdater=updater.close({timeoutMs:settlementTimeoutMs});
      const closingNative=native?native.close():Promise.resolve(null);
      const outcomes=await bounded(Promise.allSettled([Promise.allSettled([...pending].map(item=>item.task)),closingUpdater,closingNative]),settlementTimeoutMs);
      if(outcomes.some(outcome=>outcome.status==='rejected'))throw Error('map_product_settlement_unresolved');
      const raw=outcomes[1].value,nativeReceipt=outcomes[2].value;
      if(nativeReceipt&&(nativeReceipt.stopConfirmed!==true||nativeReceipt.transactionSettled!==true))throw Error('map_product_native_settlement_unresolved');
      if(raw.status!=='closed'||!raw.stopConfirmed||!raw.transactionSettled)throw Error('map_product_settlement_unresolved');
      return {status:'closed',stopConfirmed:true,transactionSettled:true,...boundary};
    },
  };
  freeze(api);installed.add(api);return api;
}
