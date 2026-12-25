// Project-owned author decisions, never model authority, source writes, builds
// or Runtime evidence. Original proposal/record v1 payloads stay immutable.
import {open,lstat,mkdir,opendir,link,unlink} from 'node:fs/promises';
import {resolve,join,dirname,isAbsolute} from 'node:path';
import {createHash,randomBytes} from 'node:crypto';
import {safeLocalPath} from './author-update.mjs';
import {parseMapFile} from './files.mjs';
import {applyRoomDesignProposal,roomDesignDocumentDigest} from './design-proposal.mjs';

const limits=Object.freeze({sourceBytes:2_000_000,recordBytes:200_000,records:128,directoryEntries:512,totalBytes:25_600_000,restored:8});
const schema='ai.native.room_design_proposal_record.v1';
const decisionSchema='ai.native.room_design_proposal_decision.v1';
const keys=['schema','projectRoot','sourcePath','sourceSha256','canonicalSourceSha256','proposalSha256','createdAt','proposal'];
const decisionKeys=['schema','projectRoot','sourcePath','sourceSha256','canonicalSourceSha256','proposalSha256','proposalId','decision','decidedAt','resultDigest'];
const proposalKeys=['schema','id','baseDigest','mapId','baseRevision','rooms','status','runtimeVerified','actorPlaytestAuthorized','productionSceneModified'];
const hash=bytes=>createHash('sha256').update(bytes).digest('hex');
const validHash=value=>typeof value==='string'&&/^[a-f0-9]{64}$/.test(value);
const validId=value=>typeof value==='string'&&/^[a-f0-9]{32}$/.test(value);
const plain=value=>value!==null&&typeof value==='object'&&!Array.isArray(value);
const check=(condition,code)=>{if(!condition)throw Error(code);};
const pathKey=path=>process.platform==='win32'?resolve(path).toLowerCase():resolve(path);
const sameStat=(a,b)=>a.dev===b.dev&&a.ino===b.ino&&a.size===b.size&&a.mtimeMs===b.mtimeMs;
const canonical=value=>Array.isArray(value)?'['+value.map(canonical).join(',')+']':plain(value)?
 '{'+Object.keys(value).sort().map(key=>JSON.stringify(key)+':'+canonical(value[key])).join(',')+'}':JSON.stringify(value);
const boundary=Object.freeze({sourceModified:false,generatorInvoked:false,runtimeVerified:false,authorAccepted:false});
const queues=new Map();
function argumentsFor(value,allowed){
 check(plain(value)&&Object.keys(value).length===allowed.length&&allowed.every(key=>Object.hasOwn(value,key))&&
  Object.keys(value).every(key=>allowed.includes(key)),'map_room_proposal_arguments_invalid');
}
function sourcePathShape(path){
 check(typeof path==='string'&&path.length<=4096&&isAbsolute(path)&&!/^(?:\\\\|\/\/)/.test(path),'map_room_proposal_source_path_invalid');
 return resolve(path);
}
async function localPath(path){
 const full=sourcePathShape(path);
 try{for(let current=full;;current=dirname(current)){
   const stat=await lstat(current);
   check(!stat.isSymbolicLink(),'map_room_proposal_reparse_denied');
   check(current===full?stat.isFile():stat.isDirectory(),'map_room_proposal_path_invalid');
   if(dirname(current)===current)break;
  }}catch(error){if(error.message?.startsWith('map_room_proposal_'))throw error;
   throw Error(error.code==='ENOENT'?'map_room_proposal_source_missing':'map_room_proposal_path_read_failed');}
 return full;
}
async function boundedRead(path,budget,kind){
 let handle;
 try{
  await localPath(path);handle=await open(path,'r');const before=await handle.stat();
  check(before.isFile()&&before.size<=budget,'map_room_proposal_'+kind+'_budget_exceeded');
  const buffer=Buffer.alloc(budget+1);let size=0;
  while(size<buffer.length){const {bytesRead}=await handle.read(buffer,size,buffer.length-size,size);if(!bytesRead)break;size+=bytesRead;}
  check(size<=budget,'map_room_proposal_'+kind+'_budget_exceeded');
  await localPath(path);const after=await handle.stat(),current=await lstat(path);
  check(sameStat(before,after)&&sameStat(after,current)&&size===after.size,'map_room_proposal_'+kind+'_changed_retry');
  return buffer.subarray(0,size);
 }catch(error){
  if(error.message?.startsWith('map_room_proposal_'))throw error;
  throw Error('map_room_proposal_'+kind+'_read_failed');
 }finally{await handle?.close();}
}
function decode(bytes,kind){
 try{return JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(bytes).replace(/^\uFEFF/,''));}
 catch{throw Error('map_room_proposal_'+kind+'_corrupt');}
}
function serial(root,work){
 const key=pathKey(root),previous=queues.get(key)??Promise.resolve(),next=previous.catch(()=>{}).then(work);
 queues.set(key,next);return next.finally(()=>{if(queues.get(key)===next)queues.delete(key);});
}
function exactKeys(value,expected){
 return plain(value)&&Object.keys(value).length===expected.length&&expected.every(key=>Object.hasOwn(value,key))&&
  Object.keys(value).every(key=>expected.includes(key));
}
function designContent(document){const content=structuredClone(document);delete content.revision;delete content.history;return canonical(content);}
function proposalEnvelope(proposal){
 check(exactKeys(proposal,proposalKeys)&&proposal.schema==='ai.native.room_design_proposal.v1'&&
  validId(proposal.id)&&validHash(proposal.baseDigest)&&proposal.status==='pending_author_review'&&
  typeof proposal.mapId==='string'&&/^[a-z][a-z0-9-]{0,63}$/.test(proposal.mapId)&&
  Number.isSafeInteger(proposal.baseRevision)&&proposal.baseRevision>=0&&Array.isArray(proposal.rooms)&&proposal.rooms.length>0&&proposal.rooms.length<=24&&
  proposal.runtimeVerified===false&&proposal.actorPlaytestAuthorized===false&&proposal.productionSceneModified===false,'map_room_proposal_proposal_invalid');
}

export function createRoomProposalStore(projectRoot){
 check(typeof projectRoot==='string'&&isAbsolute(projectRoot)&&!/^(?:\\\\|\/\/)/.test(projectRoot),'map_room_proposal_project_invalid');
 const root=resolve(projectRoot),directory=join(root,'.codex-work/agent-design-proposals');
 async function source(input,baseDigest){
  check(validHash(input.sourceSha256)&&validHash(baseDigest),'map_room_proposal_source_binding_invalid');
  const path=await localPath(input.sourcePath),bytes=await boundedRead(path,limits.sourceBytes,'source');
  check(hash(bytes)===input.sourceSha256,'map_room_proposal_source_changed');
  let document;try{document=parseMapFile(new TextDecoder('utf-8',{fatal:true}).decode(bytes));}
  catch{throw Error('map_room_proposal_source_corrupt');}
  check(await roomDesignDocumentDigest(document)===baseDigest,'map_room_proposal_canonical_mismatch');
  return {path,document};
 }
 function validateRecord(record,id){
  check(exactKeys(record,keys)&&record.schema===schema,'map_room_proposal_record_corrupt');
  check(typeof record.projectRoot==='string'&&isAbsolute(record.projectRoot)&&pathKey(record.projectRoot)===pathKey(root),'map_room_proposal_project_mismatch');
  check(typeof record.sourcePath==='string'&&isAbsolute(record.sourcePath)&&!/^(?:\\\\|\/\/)/.test(record.sourcePath)&&
   validHash(record.sourceSha256)&&validHash(record.canonicalSourceSha256)&&validHash(record.proposalSha256)&&
   typeof record.createdAt==='string'&&Number.isFinite(Date.parse(record.createdAt))&&plain(record.proposal)&&
   record.proposal.id===id&&record.proposal.status==='pending_author_review'&&
   record.proposal.baseDigest===record.canonicalSourceSha256&&hash(canonical(record.proposal))===record.proposalSha256,
   'map_room_proposal_record_corrupt');
  proposalEnvelope(record.proposal);
  return record;
 }
 function validateDecision(decision,id){
  check(exactKeys(decision,decisionKeys)&&decision.schema===decisionSchema,'map_room_proposal_decision_corrupt');
  check(typeof decision.projectRoot==='string'&&isAbsolute(decision.projectRoot)&&pathKey(decision.projectRoot)===pathKey(root),'map_room_proposal_project_mismatch');
  check(typeof decision.sourcePath==='string'&&isAbsolute(decision.sourcePath)&&!/^(?:\\\\|\/\/)/.test(decision.sourcePath)&&
   validHash(decision.sourceSha256)&&validHash(decision.canonicalSourceSha256)&&validHash(decision.proposalSha256)&&
   decision.proposalId===id&&['accepted','rejected'].includes(decision.decision)&&
   typeof decision.decidedAt==='string'&&Number.isFinite(Date.parse(decision.decidedAt))&&
   (decision.decision==='accepted'?validHash(decision.resultDigest):decision.resultDigest===null),'map_room_proposal_decision_corrupt');
  return decision;
 }
 function matchDecision(record,decision){
  check(decision.proposalId===record.proposal.id&&pathKey(decision.sourcePath)===pathKey(record.sourcePath)&&
   decision.sourceSha256===record.sourceSha256&&decision.canonicalSourceSha256===record.canonicalSourceSha256&&
   decision.proposalSha256===record.proposalSha256,'map_room_proposal_decision_binding_invalid');
 }
 async function records(){
  let dir;const entries=[],decisions=new Map();let total=0,count=0;
  try{
   await safeLocalPath(root,directory);dir=await opendir(directory);
   for await(const entry of dir){
    check(++count<=limits.directoryEntries,'map_room_proposal_directory_budget_exceeded');
    const kind=entry.name.endsWith('.record.json')?'record':entry.name.endsWith('.decision.json')?'decision':null;
    if(!kind)continue;
    check(new RegExp('^[a-f0-9]{32}\\.'+kind+'\\.json$').test(entry.name),'map_room_proposal_'+kind+'_name_invalid');
    check(kind==='record'?entries.length<limits.records:decisions.size<limits.records,'map_room_proposal_history_budget_exceeded');
    const path=await safeLocalPath(root,join(directory,entry.name)),bytes=await boundedRead(path,limits.recordBytes,kind);
    check((total+=bytes.length)<=limits.totalBytes,'map_room_proposal_history_budget_exceeded');
    const id=entry.name.slice(0,32),value=decode(bytes,kind);
    if(kind==='record')entries.push(validateRecord(value,id));else decisions.set(id,validateDecision(value,id));
   }
   for(const [id,decision]of decisions){const record=entries.find(item=>item.proposal.id===id);
    check(record,'map_room_proposal_decision_record_missing');matchDecision(record,decision);}
   return {entries,decisions,totalBytes:total,directoryEntries:count};
  }catch(error){
   if(error.code==='ENOENT')return {entries:[],decisions:new Map(),totalBytes:0,directoryEntries:0};
   if(error.message?.startsWith('map_room_proposal_'))throw error;
   throw Error('map_room_proposal_store_read_failed');
  }
 }
 function bindingFor(input,stored){
  check(plain(input.proposal)&&validId(input.proposal.id)&&input.proposal.status==='pending_author_review'&&
   validHash(input.proposal.baseDigest)&&validHash(input.sourceSha256),'map_room_proposal_source_binding_invalid');
  proposalEnvelope(input.proposal);
  const path=sourcePathShape(input.sourcePath),record=stored.entries.find(item=>item.proposal.id===input.proposal.id);
  if(record)check(pathKey(record.sourcePath)===pathKey(path)&&record.sourceSha256===input.sourceSha256&&
   record.canonicalSourceSha256===input.proposal.baseDigest&&record.proposalSha256===hash(canonical(input.proposal)),
   'map_room_proposal_resolution_binding_invalid');
  return record;
 }
 // link() publishes the synced inode only if target is absent, across Node
 // processes. EEXIST never replaces the winner; callers compare its receipt.
 async function publish(target,bytes,kind,{assertActive,beforePublish=async()=>{},existing}){
  const temporary=await safeLocalPath(root,target+'.'+randomBytes(16).toString('hex')+'.tmp');let handle;
  try{
   assertActive();handle=await open(temporary,'wx');await handle.writeFile(bytes);await handle.sync();await handle.close();handle=null;
   await beforePublish();await safeLocalPath(root,target);assertActive();
   try{await link(temporary,target);return true;}catch(error){if(error.code!=='EEXIST')throw error;await existing();return false;}
  }catch(error){
   if(error.message?.startsWith('map_room_proposal_')||error.name==='AbortError')throw error;
   throw Error('map_room_proposal_'+kind+'_failed');
  }finally{await handle?.close();await unlink(temporary).catch(error=>{if(error.code!=='ENOENT')throw error;});}
 }
 const api={
  async save(input,{assertActive=()=>{}}={}){
   argumentsFor(input,['proposal','sourcePath','sourceSha256']);
   check(Buffer.byteLength(JSON.stringify(input))<=limits.recordBytes,'map_room_proposal_record_budget_exceeded');
   input=structuredClone(input);
   return serial(root,async()=>{
    assertActive();check(plain(input.proposal),'map_room_proposal_proposal_invalid');
    const proposal=structuredClone(input.proposal),binding=await source(input,proposal.baseDigest);
    try{await applyRoomDesignProposal(binding.document,proposal);}catch{throw Error('map_room_proposal_proposal_invalid');}
    const stored=await records(),previous=stored.entries.find(record=>record.proposal.id===proposal.id);
    check(!stored.decisions.has(proposal.id),'map_room_proposal_already_resolved');
    if(previous){
     check(pathKey(previous.sourcePath)===pathKey(binding.path)&&previous.sourceSha256===input.sourceSha256&&
      previous.proposalSha256===hash(canonical(proposal)),'map_room_proposal_id_conflict');
    }else{
     check(stored.entries.length<limits.records,'map_room_proposal_history_budget_exceeded');
     const record={schema,projectRoot:root,sourcePath:binding.path,sourceSha256:input.sourceSha256,
      canonicalSourceSha256:proposal.baseDigest,proposalSha256:hash(canonical(proposal)),createdAt:new Date().toISOString(),proposal};
     const bytes=Buffer.from(JSON.stringify(record,null,2));check(bytes.length<=limits.recordBytes,'map_room_proposal_record_budget_exceeded');
     check(stored.totalBytes+bytes.length<=limits.totalBytes,'map_room_proposal_history_budget_exceeded');
     check(stored.directoryEntries+2<=limits.directoryEntries,'map_room_proposal_directory_budget_exceeded');
     await mkdir(await safeLocalPath(root,directory),{recursive:true});
     const target=await safeLocalPath(root,join(directory,proposal.id+'.record.json'));
     await publish(target,bytes,'save',{assertActive,beforePublish:()=>source(input,proposal.baseDigest),existing:async()=>{
      const winner=validateRecord(decode(await boundedRead(target,limits.recordBytes,'record'),'record'),proposal.id);
      check(pathKey(winner.sourcePath)===pathKey(binding.path)&&winner.sourceSha256===input.sourceSha256&&
       winner.proposalSha256===record.proposalSha256,'map_room_proposal_id_conflict');
     }});
    }
    check(!(await records()).decisions.has(proposal.id),'map_room_proposal_already_resolved');assertActive();
    return {schema:'ai.native.room_proposal_saved.v1',proposalId:proposal.id,status:'pending_author_review',persisted:true,...boundary};
   });
  },
  async inspect(input,{assertActive=()=>{}}={}){
   argumentsFor(input,['proposal','sourcePath','sourceSha256']);input=structuredClone(input);assertActive();
   const stored=await records(),record=bindingFor(input,stored),decision=stored.decisions.get(input.proposal.id);assertActive();
   return {schema:'ai.native.room_proposal_history_state.v1',available:!!record,proposalId:input.proposal.id,
    status:decision?.decision??(record?'pending_author_review':'untracked'),persisted:!!record,
    ...(decision?{decision:decision.decision,resultDigest:decision.resultDigest}:{}),...boundary};
  },
  async resolve(input,{assertActive=()=>{}}={}){
   argumentsFor(input,['proposal','sourcePath','sourceSha256','decision','document']);
   check(['accepted','rejected'].includes(input.decision),'map_room_proposal_decision_invalid');
   check(Buffer.byteLength(JSON.stringify(input))<=limits.sourceBytes+limits.recordBytes,'map_room_proposal_resolution_budget_exceeded');
   check(input.decision==='accepted'?plain(input.document):input.document===null,'map_room_proposal_resolution_document_invalid');
   input=structuredClone(input);
   return serial(root,async()=>{
    assertActive();const stored=await records(),record=bindingFor(input,stored);
    check(record,'map_room_proposal_record_missing');let resultDigest=null;
    const previous=stored.decisions.get(record.proposal.id);
    const compare=decision=>{
     matchDecision(record,decision);
     check(decision.decision===input.decision&&decision.resultDigest===resultDigest,'map_room_proposal_decision_conflict');
    };
    if(previous){
     // Lost response retries read a confirmed immutable receipt. Saving the
     // source afterwards must not prevent this read or authorize a new write.
     if(input.decision==='accepted'){
      let actual;try{actual=parseMapFile(JSON.stringify(input.document));}catch{throw Error('map_room_proposal_resolution_document_invalid');}
      resultDigest=await roomDesignDocumentDigest(actual);
     }
     compare(previous);assertActive();return {schema:'ai.native.room_proposal_decision_saved.v1',proposalId:record.proposal.id,
      status:previous.decision,persisted:true,idempotent:true,resultDigest:previous.resultDigest,...boundary,authorAccepted:previous.decision==='accepted'};
    }
    const verifyAccepted=async()=>{
     const binding=await source(input,record.canonicalSourceSha256);let expected,actual;
     try{expected=(await applyRoomDesignProposal(binding.document,input.proposal)).document;
      actual=parseMapFile(JSON.stringify(input.document));}
     catch{throw Error('map_room_proposal_resolution_document_invalid');}
     check(designContent(actual)===designContent(expected),'map_room_proposal_resolution_design_mismatch');
     return roomDesignDocumentDigest(actual);
    };
    if(input.decision==='accepted')resultDigest=await verifyAccepted();
    const decision={schema:decisionSchema,projectRoot:root,sourcePath:record.sourcePath,sourceSha256:record.sourceSha256,
     canonicalSourceSha256:record.canonicalSourceSha256,proposalSha256:record.proposalSha256,proposalId:record.proposal.id,
     decision:input.decision,decidedAt:new Date().toISOString(),resultDigest};
    const target=await safeLocalPath(root,join(directory,record.proposal.id+'.decision.json')),
     bytes=Buffer.from(JSON.stringify(decision,null,2));check(bytes.length<=limits.recordBytes,'map_room_proposal_decision_budget_exceeded');
    check(stored.totalBytes+bytes.length<=limits.totalBytes,'map_room_proposal_history_budget_exceeded');
    check(stored.directoryEntries+2<=limits.directoryEntries,'map_room_proposal_directory_budget_exceeded');
    const published=await publish(target,bytes,'decision_save',{assertActive,beforePublish:async()=>{
     if(input.decision==='accepted')check(await verifyAccepted()===resultDigest,'map_room_proposal_resolution_changed_retry');
    },existing:async()=>compare(validateDecision(decode(await boundedRead(target,limits.recordBytes,'decision'),'decision'),record.proposal.id))});
    assertActive();return {schema:'ai.native.room_proposal_decision_saved.v1',proposalId:record.proposal.id,status:input.decision,
     persisted:true,idempotent:!published,resultDigest,...boundary,authorAccepted:input.decision==='accepted'};
   });
  },
  async list(input,{assertActive=()=>{}}={}){
   argumentsFor(input,['sourcePath','sourceSha256','baseDigest']);
   assertActive();const binding=await source(input,input.baseDigest),stored=await records(),proposals=[],diagnostics=[];let resolvedProposalCount=0;
   for(const record of stored.entries){
    if(pathKey(record.sourcePath)!==pathKey(binding.path)){
     if(record.sourceSha256===input.sourceSha256&&record.canonicalSourceSha256===input.baseDigest)
      diagnostics.push({code:'map_room_proposal_source_path_mismatch',proposalId:record.proposal.id});continue;
    }
    // Resolved history belongs to this source path even after Save/Update has
    // changed the file. It is not a stale proposal to adopt again.
    if(stored.decisions.has(record.proposal.id)){resolvedProposalCount++;continue;}
    if(record.sourceSha256!==input.sourceSha256||record.canonicalSourceSha256!==input.baseDigest){
     diagnostics.push({code:'map_room_proposal_source_changed',proposalId:record.proposal.id});continue;
    }
    try{await applyRoomDesignProposal(binding.document,record.proposal);}catch{throw Error('map_room_proposal_proposal_invalid');}
    proposals.push({proposal:structuredClone(record.proposal),createdAt:record.createdAt});
   }
   check(proposals.length<=limits.restored,'map_room_proposal_restore_budget_exceeded');
   proposals.sort((a,b)=>a.createdAt.localeCompare(b.createdAt)||a.proposal.id.localeCompare(b.proposal.id));assertActive();
   return {schema:'ai.native.room_proposal_restored.v1',proposals:proposals.map(({proposal})=>({proposal})),restoredCount:proposals.length,
    staleProposalCount:diagnostics.length,resolvedProposalCount,diagnostics,...boundary};
  },
 };
 return Object.freeze(api);
}
