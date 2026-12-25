// AI Native sidecar protocol v1, not the upstream SDK wire protocol.
import {once} from 'node:events';
const METHODS = {
  'session.create': [], 'session.prompt': ['sessionId','text'],
  'session.list': [], 'session.resume': ['sessionId'],
  'session.timeline': ['sessionId'], 'session.close': ['sessionId'],
  'job.status': ['jobId'], 'job.cancel': ['jobId'], 'shutdown': [],
};
export async function dispatch(service, request) {
  if (!request || request.jsonrpc !== '2.0' || !Object.hasOwn(METHODS, request.method) ||
      !(typeof request.id === 'string' || Number.isSafeInteger(request.id)) ||
      Object.keys(request).some(key => !['jsonrpc','id','method','params'].includes(key))) throw Error('protocol_request_invalid');
  const params = request.params ?? {}, expected = METHODS[request.method];
  const allowed = request.method === 'session.prompt' ? [...expected, 'reasoningEffort'] : expected;
  if (!params || Array.isArray(params) || typeof params !== 'object' || Object.keys(params).some(key => !allowed.includes(key)) || expected.some(key => !Object.hasOwn(params,key))) throw Error('protocol_params_invalid');
  switch (request.method) {
    case 'session.create': return service.createSession();
    case 'session.list': return service.listSessions();
    case 'session.resume': return service.resumeSession(params.sessionId);
    case 'session.prompt': return service.start(params);
    case 'session.timeline': return service.timeline(params.sessionId);
    case 'session.close': return service.closeSession(params.sessionId);
    case 'job.status': return service.status(params.jobId);
    case 'job.cancel': return service.cancel(params.jobId);
    case 'shutdown': return service.close();
  }
}

export async function serve(service, {input, output, maxLineBytes = 1_048_576, maxInFlight = 32, maxResponseBytes = 1_048_576, outputDrainTimeoutMs = 5_000, requestDispatch = dispatch}) {
  if (![maxLineBytes,maxInFlight,maxResponseBytes,outputDrainTimeoutMs].every(n=>Number.isSafeInteger(n)&&n>0) || maxResponseBytes<256) throw Error('protocol_budget_invalid');
  if(typeof requestDispatch !== 'function')throw Error('protocol_dispatch_invalid');
  let pending = Buffer.alloc(0), stopped = false, writeFailure, outputTail = Promise.resolve();
  const inFlight = new Set(), ids = new Set();
  function write(value) {
    let serialized = JSON.stringify(value) + '\n';
    const actualBytes = Buffer.byteLength(serialized);
    if (actualBytes > maxResponseBytes) serialized = JSON.stringify({jsonrpc:'2.0',id:value.id,error:{code:-32001,message:'protocol_response_budget_exceeded',data:{limitBytes:maxResponseBytes,actualBytes}}})+'\n';
    // IDs are untrusted too; an oversized ID must not defeat the error budget.
    if (Buffer.byteLength(serialized)>maxResponseBytes) serialized=JSON.stringify({jsonrpc:'2.0',id:null,error:{code:-32001,message:'protocol_response_budget_exceeded'}})+'\n';
    const task=outputTail.then(async()=>{
      if(writeFailure)throw writeFailure;
      if(output.destroyed||output.writableEnded)throw Error('protocol_output_closed');
      if(!output.write(serialized)){
        const controller=new AbortController();
        const timer=setTimeout(()=>controller.abort(Error('protocol_output_stalled')),outputDrainTimeoutMs);
        try{await once(output,'drain',{signal:controller.signal});}finally{clearTimeout(timer);}
      }
    });
    outputTail=task.catch(error=>{writeFailure??=error;stopped=true;input.destroy?.();});
    return task;
  }
  async function line(bytes) {
    let request;
    try {request = JSON.parse(bytes.toString('utf8'));} catch {await write({jsonrpc:'2.0',id:null,error:{code:-32700,message:'invalid_json'}}); return;}
    const id = typeof request?.id === 'string' || Number.isSafeInteger(request?.id) ? request.id : null;
    if (inFlight.size >= maxInFlight || ids.has(id)) {await write({jsonrpc:'2.0',id,error:{code:-32000,message:'request_busy_or_duplicate'}}); return;}
    ids.add(id);
    const task = Promise.resolve().then(() => requestDispatch(service,request)).then(async result => {
      await write({jsonrpc:'2.0',id,result}); if(request.method==='shutdown'){stopped=true; input.destroy?.();}
    }, error => write({jsonrpc:'2.0',id,error:{code:-32000,message:error.message}})).finally(() => {ids.delete(id);inFlight.delete(task);});
    inFlight.add(task);
    // A closed/stalled client is a transport failure, not an unhandled rejection.
    task.catch(()=>{});
  }
  try {
    for await (const chunk of input) {
      if (stopped) break;
      pending = Buffer.concat([pending, Buffer.isBuffer(chunk) ? chunk : Buffer.from(chunk)]);
      let newline;
      while ((newline = pending.indexOf(10)) !== -1) {
        if (newline > maxLineBytes) throw Error('protocol_line_budget_exceeded');
        const bytes = pending.subarray(0,newline); pending = pending.subarray(newline+1);
        if (bytes.length) await line(bytes);
        if(stopped)break;
      }
      if(pending.length>maxLineBytes)throw Error('protocol_line_budget_exceeded');
    }
    if(pending.length&&!stopped)throw Error('protocol_incomplete_line');
  } catch(error) {
    if(!stopped)await write({jsonrpc:'2.0',id:null,error:{code:-32000,message:error.message}}).catch(()=>{});
  } finally {
    await service.close();
    await Promise.allSettled(inFlight);
    await outputTail;
  }
  if(writeFailure)throw writeFailure;
}
