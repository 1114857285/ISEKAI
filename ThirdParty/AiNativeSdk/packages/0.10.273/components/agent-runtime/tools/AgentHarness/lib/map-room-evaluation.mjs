// Bounded read-only candidate checks through the SAME installed import CLI.
// A model chooses published room-relative selections, never files, geometry,
// Calibration, native commands, exported assets or Runtime authority.
import {createHash} from 'node:crypto';
import {mkdtemp,open,writeFile,rm,realpath,lstat} from 'node:fs/promises';
import {tmpdir} from 'node:os';
import {resolve,join,dirname,isAbsolute,sep} from 'node:path';
import {spawn} from 'node:child_process';
import {parseMapFile} from '../../RoomSketch/files.mjs';
import {applyMapRoomSelections} from './map-room-intent.mjs';

const installed=new WeakSet(),plain=value=>value!==null&&typeof value==='object'&&!Array.isArray(value);
const sha=value=>createHash('sha256').update(value).digest('hex');
const validHash=value=>typeof value==='string'&&/^[a-f0-9]{64}$/.test(value);
const count=value=>Number.isSafeInteger(value)&&value>=0&&value<=1_000_000?value:null;
const roomIdentity=value=>typeof value==='string'&&/^r-[a-z0-9-]{1,48}$/.test(value)?value:null;
const groupIdentity=value=>typeof value==='string'&&/^[a-z][a-z0-9-]{0,31}$/.test(value)?value:null;
const boundary=Object.freeze({sourceModified:false,catalogModified:false,assetsExported:false,gameStarted:false,
  runtimeVerified:false,visualQualityVerified:false,semanticCoverageVerified:false,
  actorPlaytestAuthorized:false,productionSceneModified:false,humanAcceptanceVerified:false});
const reasons=new Set(['outside_room_or_use_space','shell_or_partition_collision','protected_transit',
  'asset_or_use_space_collision','no_single_support_patch','invalid_local_relation',
  'circulation_no_route','circulation_insufficient_detour','circulation_no_clear_path']);
const limitation='This finite deterministic candidate search is not exhaustive and does not prove global infeasibility. A static candidate is not Runtime, visual, semantic or human acceptance.';

function canonical(value){
  if(Array.isArray(value))return '['+value.map(canonical).join(',')+']';
  if(plain(value))return '{'+Object.keys(value).sort().map(key=>JSON.stringify(key)+':'+canonical(value[key])).join(',')+'}';
  return JSON.stringify(value);
}
function rejectionReasons(value){
  const projected=new Map();
  if(plain(value))for(const [key,raw]of Object.entries(value).slice(0,64)){
    const n=count(raw);if(n===null)continue;
    const reason=reasons.has(key)?key:'other_candidate_rejection';
    projected.set(reason,Math.min(1_000_000,(projected.get(reason)??0)+n));
  }
  return [...projected].sort(([a],[b])=>a<b?-1:a>b?1:0).map(([reason,count])=>({reason,count}));
}
// Extract one balanced JSON object, ignoring trailing human help text. Never
// publish the raw object: it may contain candidate centres and native probes.
function jsonObject(text,start){
  let depth=0,string=false,escaped=false;
  for(let i=start;i<Math.min(text.length,start+200_000);i++){
    const c=text[i];if(string){if(escaped)escaped=false;else if(c==='\\')escaped=true;else if(c==='"')string=false;continue;}
    if(c==='"')string=true;else if(c==='{')depth++;else if(c==='}'&&--depth===0){try{return JSON.parse(text.slice(start,i+1));}catch{return null;}}
  }return null;
}
export function projectActivityFailure(detail){
  if(typeof detail!=='string'||detail.length>2_000_000)return null;
  // Idempotent projection when the adapter has already sanitized this report.
  if(detail.trim().startsWith('{')){
    let value;try{value=JSON.parse(detail);}catch{}
    const keys=['code','roomId','groupId','required','accepted','rejectionReasons','searchExhaustive','globalInfeasibilityProven'];
    if(plain(value)&&Object.keys(value).length===keys.length&&keys.every(key=>Object.hasOwn(value,key))&&
      value.code==='activity_no_feasible_layout'&&roomIdentity(value.roomId)&&groupIdentity(value.groupId)&&
      (value.required===null||count(value.required)!==null)&&(value.accepted===null||count(value.accepted)!==null)&&
      value.searchExhaustive===false&&value.globalInfeasibilityProven===false&&Array.isArray(value.rejectionReasons)&&
      value.rejectionReasons.length<=32&&value.rejectionReasons.every(row=>plain(row)&&Object.keys(row).length===2&&
        (reasons.has(row.reason)||row.reason==='other_candidate_rejection')&&count(row.count)!==null))return structuredClone(value);
  }
  const match=/activity_no_feasible_layout:(r-[a-z0-9-]{1,48}):([a-z][a-z0-9-]{0,31}):\s*\{/.exec(detail);
  if(!match)return null;
  const raw=jsonObject(detail,match.index+match[0].length-1);
  return {code:'activity_no_feasible_layout',roomId:roomIdentity(match[1]),groupId:groupIdentity(match[2]),
    required:count(raw?.required),accepted:count(raw?.accepted),
    rejectionReasons:rejectionReasons(raw?.rejected),searchExhaustive:false,globalInfeasibilityProven:false};
}
// Shared model-facing diagnostic projection. Local importer reports keep the
// full diagnosis; a tool reply must not leak solver coordinates through errors.
export function sanitizeMapGeneratorDiagnostic(detail){
  const activity=projectActivityFailure(detail);if(activity)return JSON.stringify(activity);
  const text=String(detail??'');
  // Other structured/internal diagnostics are deliberately not replayed.
  if(/[\[\]{}]|(?:center|transform|worldPosition|reservations|probes)\s*[:=]/i.test(text.replace(/\[本地路径\]/g,''))){
    const code=/(?:^|\b)((?:activity|interior|partition|vertical|native|lighting|decor|map_task|map_product)_[a-z0-9_]{1,80})(?:\b|:)/.exec(text)?.[1]??'map_generator_diagnostic_redacted';
    return code+': Structured local diagnostics retained by the host; coordinates and paths are not model input.';
  }
  return text.replace(/(?:[A-Za-z]:[\\/]|\\\\)[^\s"'<>]*/g,'[本地路径]')
    .replace(/(?:^|\s)\/(?:[^\s"'<>]+\/)[^\s"'<>]*/g,' [本地路径]')
    .replace(/[\u0000-\u001f\u007f]/g,' ').replace(/\s+/g,' ').slice(0,1200);
}
function safeCode(value,fallback='static_compile_failed'){
  const candidate=typeof value==='string'?/[a-z][a-z0-9_]{5,95}/.exec(value)?.[0]:null;
  return candidate&&/^(?:activity|interior|partition|vertical|native|lighting|decor|fixture|construction|purpose|site|map_room)_/.test(candidate)?candidate:fallback;
}
function selectionsDigest(selections){
  const rows=structuredClone(selections).sort((a,b)=>a.roomId<b.roomId?-1:a.roomId>b.roomId?1:0);
  for(const row of rows)if(row.activityGroups)row.activityGroups.sort((a,b)=>a.id<b.id?-1:a.id>b.id?1:0);
  return sha(canonical(rows));
}
function requestedGroups(candidate){
  return candidate.rooms.flatMap(room=>(room.furnishing?.activityGroups??[]).map(group=>({
    roomId:room.id,groupId:group.id,moduleId:group.moduleId,placement:group.placement,
    required:group.count,accepted:null,status:'not_evaluated',rejectionReasons:[],candidateCount:null,evaluatedCandidates:null,
  }))).sort((a,b)=>(a.roomId+'\0'+a.groupId)<(b.roomId+'\0'+b.groupId)?-1:1);
}
function projectReport(report,candidate){
  const groups=requestedGroups(candidate),failure=projectActivityFailure(report.rawError??report.error),
    decisions=report.interiorPreflight?.activityDecisions;
  const seen=new Set();let invalid=false;
  if(Array.isArray(decisions)&&decisions.length<=384)for(const row of decisions){
    if(!plain(row)){invalid=true;continue;}
    const group=groups.find(group=>group.roomId===row.roomId&&group.groupId===row.groupId);
    if(!group)continue;
    const key=group.roomId+'\0'+group.groupId;
    if(seen.has(key)){invalid=true;continue;}seen.add(key);
    const accepted=Array.isArray(row.accepted)?row.accepted.length:count(row.accepted);
    // No success by status alone: the exact author-required count must be
    // reflected in the shared solver's decision, including all atomic members.
    const exactRange=Array.isArray(row.requestedRange)&&row.requestedRange.length===2&&row.requestedRange.every(n=>n===group.required);
    if(accepted!==null&&accepted<=16){group.accepted=accepted;group.status=accepted===group.required&&exactRange?'accepted':'rejected';}
    if(!exactRange)invalid=true;
    group.rejectionReasons=rejectionReasons(row.rejected);
    group.candidateCount=count(row.candidateCount);group.evaluatedCandidates=count(row.evaluatedCandidates);
  }
  if(failure){
    const group=groups.find(group=>group.roomId===failure.roomId&&group.groupId===failure.groupId);
    if(group){
      if(failure.required!==group.required||failure.accepted===null||failure.accepted>group.required)invalid=true;
      group.accepted=failure.accepted;group.status='rejected';group.rejectionReasons=failure.rejectionReasons;
    }
  }
  const codes=Array.isArray(report.findings)?report.findings.slice(0,48).map(finding=>({
    code:safeCode(finding.code),kind:['error','unsupported','unknown','notice'].includes(finding.kind)?finding.kind:'error',
    ids:(Array.isArray(finding.ids)?finding.ids:[]).filter(id=>candidate.rooms.some(room=>room.id===id)||candidate.doors.some(door=>door.id===id)).slice(0,48),
  })):[];
  const compiled=report.status==='compiled_pending_runtime';
  const missing=invalid||(compiled&&groups.some(group=>group.status!=='accepted'));
  const status=missing?'unavailable':compiled?'static_candidate':report.status==='needs_authoring_confirmation'?'confirmation_required':'blocked';
  return {status,compileStatus:compiled?'compiled_pending_runtime':report.status==='needs_authoring_confirmation'?'needs_authoring_confirmation':'failed',
    groups,findings:missing?[{code:'activity_decision_evidence_missing',kind:'unknown',ids:[]}]:codes,
    failure:failure?{...failure,roomId:candidate.rooms.some(room=>room.id===failure.roomId)?failure.roomId:null,
      required:groups.find(group=>group.roomId===failure.roomId&&group.groupId===failure.groupId)?.required??null,
      groupId:groups.some(group=>group.roomId===failure.roomId&&group.groupId===failure.groupId)?failure.groupId:null}:
      status==='blocked'?{code:safeCode(report.rawError??report.error),roomId:null,groupId:null,required:null,accepted:null,rejectionReasons:[]}:null,
    parts:count(report.parts),instances:count(report.interiorPreflight?.instances),
    preflightAssetExportPending:report.interiorPreflight?.preflightAssetExportPending===true};
}
async function localFile(path,maxBytes){
  if(typeof path!=='string'||!isAbsolute(path)||path.length>4096||/^(?:\\\\|\/\/)/.test(path))throw Error('map_room_evaluation_binding_invalid');
  const full=resolve(path);for(let item=full;;item=dirname(item)){
    const stat=await lstat(item);if(stat.isSymbolicLink())throw Error('map_room_evaluation_binding_reparse_rejected');
    if(item===full&&(!stat.isFile()||stat.size>maxBytes))throw Error('map_room_evaluation_binding_file_invalid');
    if(dirname(item)===item)break;
  }return full;
}
async function boundedRead(path,maxBytes){
  const full=await localFile(path,maxBytes),handle=await open(full,'r');
  try{
    const before=await handle.stat();if(!before.isFile()||before.size>maxBytes)throw Error('map_room_evaluation_binding_file_invalid');
    const bytes=Buffer.alloc(before.size+1);let length=0;
    while(length<bytes.length){const {bytesRead}=await handle.read(bytes,length,bytes.length-length,length);if(!bytesRead)break;length+=bytesRead;}
    if(length>maxBytes)throw Error('map_room_evaluation_read_budget_exceeded');
    await localFile(full,maxBytes);const after=await handle.stat(),atPath=await lstat(full);
    const same=(a,b)=>a.dev===b.dev&&a.ino===b.ino&&a.size===b.size&&a.mtimeMs===b.mtimeMs;
    if(!same(before,after)||!same(after,atPath)||length!==after.size)throw Error('map_room_evaluation_binding_changed');
    return bytes.subarray(0,length);
  }finally{await handle.close();}
}
async function runCompile(paths,input,out,signal){
  signal?.throwIfAborted();
  return new Promise((done,reject)=>{
    const child=spawn(process.execPath,[paths.compilePath,input,out,paths.compilerPath,'','','',paths.calibrationPath],
      {windowsHide:true,stdio:['ignore','pipe','pipe']});
    let bytes=0,limit=null,stopper=null;
    const stop=reason=>{
      if(limit)return;limit=reason;
      // Kill ONLY this owned static CLI tree, including a native compile child.
      // Never infer that an unrelated engine/Runtime or user task has stopped.
      if(process.platform==='win32'&&child.pid){stopper=spawn('taskkill.exe',['/PID',String(child.pid),'/T','/F'],{windowsHide:true,stdio:'ignore'});stopper.on('error',()=>child.kill());}
      else child.kill();
    };
    const collect=chunk=>{bytes+=chunk.length;if(bytes>2_000_000)stop('output_budget');};
    child.stdout.on('data',collect);child.stderr.on('data',collect);
    const timer=setTimeout(()=>stop('time_budget'),45000),onAbort=()=>stop('cancelled');
    signal?.addEventListener('abort',onAbort,{once:true});
    const finish=()=>{clearTimeout(timer);signal?.removeEventListener('abort',onAbort);};
    child.once('error',()=>{finish();reject(Error('map_room_evaluation_compiler_start_failed'));});
    child.once('close',code=>{finish();done({code,limit});});
    if(signal?.aborted)onAbort();
  });
}
export const isMapRoomEvaluator=value=>installed.has(value);
export function createMapRoomEvaluator(binding=null){
  if(binding!==null&&(!plain(binding)||Object.keys(binding).some(key=>!['compilePath','compilerPath','calibrationPath',
    'compileSha256','compilerSha256','calibrationSha256','packageVersion','packageContentSha256'].includes(key))||
    ['compilePath','compilerPath','calibrationPath'].some(key=>typeof binding[key]!=='string'||!isAbsolute(binding[key]))||
    ['compileSha256','compilerSha256','calibrationSha256'].some(key=>!validHash(binding[key]))||
    typeof binding.packageVersion!=='string'||!/^\d+\.\d+\.\d+$/.test(binding.packageVersion)||!validHash(binding.packageContentSha256)))
    throw Error('map_room_evaluation_binding_invalid');
  const config=binding?structuredClone(binding):null;let busy=false;
  const api={configured:config!==null,deploymentBinding:sha(canonical(config??{status:'unconfigured'})),
    async evaluate({document,roomSelections,sourceSha256},{signal}={}){
      signal?.throwIfAborted();
      const original=parseMapFile(JSON.stringify(document)),choice=applyMapRoomSelections(original,roomSelections),candidate=choice.document;
      if(sourceSha256!==undefined&&!validHash(sourceSha256))throw Error('map_room_evaluation_source_hash_invalid');
      const base={schema:'ai.native.map_room_selection_evaluation.v1',sourceSha256:sourceSha256??null,
        canonicalSourceSha256:sha(canonical(original)),selectionSha256:selectionsDigest(roomSelections),candidateSha256:sha(canonical(candidate)),
        groups:requestedGroups(candidate),findings:[],failure:null,searchExhaustive:false,globalInfeasibilityProven:false,
        limitedTo:'existing_import_static_preflight',candidateScope:'current_selections_and_existing_author_choices',
        limitation,authorAcceptanceRequired:true,automaticQuantityReduction:false,proposalRequiredForNewComposition:true,generationLlmCalls:0,...boundary};
      if(!config)return {...base,status:'unavailable',findings:[{code:'map_room_evaluation_unconfigured',kind:'unknown',ids:[]}]};
      if(busy)return {...base,status:'busy'};
      busy=true;let folder;
      try{
        const paths={};for(const [key,limit]of [['compilePath',2_000_000],['compilerPath',64_000_000],['calibrationPath',2_000_000]])paths[key]=await localFile(config[key],limit);
        const hashes={};
        for(const [key,file]of [['compileSha256','compilePath'],['compilerSha256','compilerPath'],['calibrationSha256','calibrationPath']]){
          hashes[key]=sha(await boundedRead(paths[file],file==='compilerPath'?64_000_000:2_000_000));if(hashes[key]!==config[key])throw Error('map_room_evaluation_binding_changed');
        }
        signal?.throwIfAborted();folder=await mkdtemp(join(await realpath(tmpdir()),'ainative-room-evaluation-'));
        const input=join(folder,'candidate.json'),out=join(folder,'compiled');await writeFile(input,JSON.stringify(candidate),{flag:'wx'});
        const run=await runCompile(paths,input,out,signal);signal?.throwIfAborted();
        if(run.limit)throw Error('map_room_evaluation_'+run.limit);
        const report=JSON.parse((await boundedRead(join(out,'compile.report.json'),2_000_000)).toString('utf8'));
        if(!plain(report)||!['compiled_pending_runtime','needs_authoring_confirmation','failed'].includes(report.status)||
          (report.status==='compiled_pending_runtime'&&run.code!==0))throw Error('map_room_evaluation_report_invalid');
        for(const [key,file]of [['compileSha256','compilePath'],['compilerSha256','compilerPath'],['calibrationSha256','calibrationPath']])
          if(sha(await boundedRead(paths[file],file==='compilerPath'?64_000_000:2_000_000))!==hashes[key])throw Error('map_room_evaluation_binding_changed');
        return {...base,...projectReport(report,candidate),compilerBinding:{packageVersion:config.packageVersion,
          packageContentSha256:config.packageContentSha256,...hashes}};
      }catch(error){
        signal?.throwIfAborted();
        return {...base,status:'unavailable',findings:[{code:/^map_room_evaluation_[a-z_]+$/.test(error?.message??'')?error.message:'map_room_evaluation_unavailable',kind:'unknown',ids:[]}]};
      }finally{
        try{if(folder){const canonical=await realpath(folder),parent=await realpath(tmpdir());
          if(dirname(canonical)!==parent||!canonical.startsWith(parent+sep+'ainative-room-evaluation-')||(await lstat(folder)).isSymbolicLink())throw Error('map_room_evaluation_cleanup_path_rejected');
          await rm(canonical,{recursive:true,force:false});}}
        catch{throw Error('map_room_evaluation_cleanup_unresolved');}
        finally{busy=false;}
      }
    },
  };
  Object.freeze(api);installed.add(api);return api;
}
