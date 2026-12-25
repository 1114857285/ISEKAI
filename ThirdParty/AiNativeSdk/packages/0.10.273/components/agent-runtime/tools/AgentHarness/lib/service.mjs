import { randomUUID } from 'node:crypto';

// Only stable, owned machine codes become the public job error. Runtime results
// also contain messages, nested errors and event context; never stringify those
// or copy arbitrary code-shaped strings (a private value can look like an ID).
// New unrecognized codes intentionally retain the generic fallback.
const publicFailureCodes=new Set(`
  PROVIDER_CHOICES_INVALID PROVIDER_CHOICE_INVALID PROVIDER_CONTENT_INVALID PROVIDER_CONTENT_UNSUPPORTED
  PROVIDER_CREDENTIAL_RESOLUTION_FAILED PROVIDER_DATA_AFTER_FINISH PROVIDER_DATA_AFTER_TERMINAL PROVIDER_DELTA_ROLE_INVALID
  PROVIDER_DEPENDENCY_INVALID PROVIDER_DUPLICATE_TERMINAL PROVIDER_DUPLICATE_USAGE PROVIDER_FINISH_CONTENT_MISMATCH
  PROVIDER_FINISH_INVALID PROVIDER_HTTP_REJECTED PROVIDER_MESSAGES_REQUIRED PROVIDER_MESSAGE_INVALID
  PROVIDER_OPAQUE_REPLAY_UNSUPPORTED PROVIDER_OUTPUT_BUDGET_EXCEEDED PROVIDER_REASONING_EFFORT_INVALID PROVIDER_REASONING_EFFORT_UNSUPPORTED
  PROVIDER_REASONING_REPLAY_ROUTE_MISMATCH PROVIDER_REASONING_REPLAY_UNSUPPORTED
  PROVIDER_REASONING_UNSUPPORTED PROVIDER_REQUEST_BUDGET_EXCEEDED PROVIDER_REQUEST_JSON_INVALID PROVIDER_RESPONSE_BUDGET_EXCEEDED
  PROVIDER_RESPONSE_MODEL_MISMATCH PROVIDER_ROLE_UNSUPPORTED PROVIDER_ROUTE_NOT_CONFIGURED PROVIDER_STOP_INVALID
  PROVIDER_STREAM_BODY_MISSING PROVIDER_STREAM_INCOMPLETE PROVIDER_STREAM_JSON_INVALID PROVIDER_STREAM_REJECTED
  PROVIDER_STREAM_TYPE_INVALID PROVIDER_SYSTEM_INVALID PROVIDER_TEMPERATURE_INVALID PROVIDER_TOOLS_BUDGET_EXCEEDED
  PROVIDER_TOOL_ARGUMENTS_INVALID PROVIDER_TOOL_BUDGET_EXCEEDED PROVIDER_TOOL_CALL_INVALID PROVIDER_TOOL_DELTA_INVALID
  PROVIDER_TOOL_ID_CHANGED PROVIDER_TOOL_ID_INVALID PROVIDER_TOOL_NOT_ADVERTISED PROVIDER_TOOL_RESULTS_MISSING
  PROVIDER_TOOL_RESULT_UNMATCHED PROVIDER_TOOL_SCHEMA_INVALID PROVIDER_TOOL_TYPE_INVALID PROVIDER_TRANSPORT_FAILED
  PROVIDER_USAGE_INVALID responses_completed_status_invalid responses_completed_terminal_missing responses_configuration_invalid
  responses_content_type_invalid responses_credential_unavailable responses_function_arguments_invalid responses_function_call_invalid
  responses_generation_option_unsupported responses_http_error responses_incomplete responses_input_content_unsupported
  responses_input_invalid responses_input_role_unsupported responses_input_tool_arguments_invalid responses_input_tool_call_duplicate
  responses_input_tool_result_missing responses_input_tool_result_orphan responses_model_route_mismatch responses_output_invalid
  responses_output_token_budget_exceeded responses_output_token_budget_invalid responses_output_unsupported responses_provider_error
  responses_reasoning_replay_missing responses_refusal responses_replay_content_mismatch responses_replay_missing
  responses_replay_route_mismatch responses_request_aborted responses_request_byte_budget_exceeded responses_request_timeout
  responses_response_byte_budget_exceeded responses_response_model_mismatch responses_stream_after_terminal responses_stream_block_conflict
  responses_stream_body_missing responses_stream_encoding_invalid responses_stream_error responses_stream_event_invalid
  responses_stream_function_delta_invalid responses_stream_function_done_invalid responses_stream_function_start_invalid responses_stream_json_invalid
  responses_stream_terminal_mismatch responses_stream_text_delta_invalid responses_stream_text_done_invalid responses_stream_truncated_event
  responses_tool_call_budget_exceeded responses_tool_not_registered responses_tool_schema_invalid responses_transport_error
  responses_usage_invalid ABORTED TIMEOUT EMPTY_RESPONSE
  INVALID_CREDENTIAL MISSING_CREDENTIAL TOOL_ERROR MAP_PRODUCT_STOP_UNCONFIRMED
  TURN_TERMINAL_MISSING
`.trim().split(/\s+/));
const publicCode=value=>typeof value==='string'&&publicFailureCodes.has(value)?value:null;
function resultFailureCode(result){
  const errors=Array.isArray(result?.errors)?result.errors:[];
  const tools=Array.isArray(result?.toolErrors)?result.toolErrors:[];
  const codes=errors.slice(0,64).map(error=>publicCode(error?.code)).filter(Boolean);
  if(codes.includes('MAP_PRODUCT_STOP_UNCONFIRMED'))return 'MAP_PRODUCT_STOP_UNCONFIRMED';
  if(result?.budgetExceeded==='max_steps')return 'agent_max_steps_exceeded';
  if(result?.budgetExceeded==='prompt_timeout')return 'agent_prompt_timeout';
  const reason=result?.reason??result?.turnEnd?.reason;
  const direct=publicCode(result?.failureCode)??codes[0]??
    tools.slice(0,64).map(error=>publicCode(error?.error?.code)).find(Boolean)??publicCode(reason?.error?.code);
  if(direct)return direct;
  switch(reason?.kind){
    case 'max-tokens':return 'agent_output_token_limit';
    case 'aborted':return 'agent_turn_aborted';
    case 'blocked':return 'agent_turn_blocked';
    case 'error':return 'agent_turn_failed';
    default:return 'agent_turn_not_completed';
  }
}

// Process protocol/task authority only. Native state and transactions remain engine-owned.
export function createAgentService(runtime, {maxJobs = 256, timeoutMs = 60_000} = {}) {
  if(!Number.isSafeInteger(maxJobs)||maxJobs<1||maxJobs>4096||!Number.isSafeInteger(timeoutMs)||timeoutMs<1||timeoutMs>3_600_000)throw Error('service_budget_invalid');
  const jobs = new Map(), active = new Map(), sessions = new Set(), creating = new Set(), sessionClosures = new Map();
  const pendingResumeIds=new Set();
  const cancellations=new Map(),stopUnconfirmedSessions=new Set();
  const sealedSessions=new Set();
  let closing = false, closePromise;
  function requireSession(id) {
    if (!sessions.has(id)) throw Error('session_not_found');
    if (sealedSessions.has(id)) throw Error('session_closing');
  }
  function view(job) {
    const {promise, timer, ...result} = job;
    return structuredClone(result);
  }
  function requireJob(id) {
    const job = jobs.get(id); if (!job) throw Error('job_not_found'); return job;
  }
  const api = {
    async listSessions(){
      if(closing)throw Error('service_closing');
      if(typeof runtime.listSessions!=='function')throw Error('session_persistence_unavailable');
      return runtime.listSessions();
    },
    async resumeSession(sessionId){
      if(closing)throw Error('service_closing');
      if(typeof sessionId!=='string'||!/^[a-zA-Z0-9][a-zA-Z0-9_.:-]{0,127}$/.test(sessionId))throw Error('session_id_invalid');
      if(sessions.has(sessionId)||sessionClosures.has(sessionId)||pendingResumeIds.has(sessionId))throw Error('session_already_owned_or_closed');
      if(sessions.size+creating.size>=16)throw Error('session_budget_exceeded');
      if(typeof runtime.resumeSession!=='function')throw Error('session_persistence_unavailable');
      // Own the ID synchronously, including a runtime that throws on launch.
      // Counting creation promises alone allows two concurrent resumes of the
      // same durable session before either one has entered sessions.
      pendingResumeIds.add(sessionId);
      const creation=Promise.resolve().then(()=>runtime.resumeSession(sessionId));creating.add(creation);
      let result;
      try{result=await creation;sessions.add(sessionId);}finally{creating.delete(creation);pendingResumeIds.delete(sessionId);}
      if(closing){await runtime.disposeSession(sessionId);sessions.delete(sessionId);throw Error('service_closing');}
      return {...result,sessionId};
    },
    async createSession() {
      if (closing) throw Error('service_closing');
      if (sessions.size + creating.size >= 16) throw Error('session_budget_exceeded');
      const sessionId = randomUUID();
      const creation = runtime.createSession({sessionId}); creating.add(creation);
      try {await creation; sessions.add(sessionId);} finally {creating.delete(creation);}
      if (closing) {await runtime.disposeSession(sessionId); sessions.delete(sessionId); throw Error('service_closing');}
      return {sessionId};
    },
    start({sessionId, text, reasoningEffort}) {
      if (closing) throw Error('service_closing');
      requireSession(sessionId);
      if(stopUnconfirmedSessions.has(sessionId))throw Error('session_stop_unconfirmed');
      if (typeof text !== 'string' || !text.trim() || Buffer.byteLength(text, 'utf8') > 256_000) throw Error('prompt_invalid');
      if (active.has(sessionId)) throw Error('session_busy');
      if (jobs.size >= maxJobs) throw Error('job_budget_exceeded');
      const job = {jobId: randomUUID(), sessionId, status: 'running', startedAt: new Date().toISOString(), cancelRequested: false, timeoutRequested: false};
      jobs.set(job.jobId, job); active.set(sessionId, job);
      // Promise starts after registration, so an immediately received cancel is owned.
      job.promise = Promise.resolve().then(async () => {
        if (job.cancelRequested) return;
        return runtime.prompt(sessionId, text, reasoningEffort === undefined ? {} : {reasoningEffort});
      }).then(result => {
        job.result = result ?? null;
        const status = result?.status;
        job.status = job.cancelRequested ? (job.stopUnconfirmed||result?.domainStopConfirmed===false?'stop_unconfirmed':'cancelling') : status === 'completed' ? 'completed' : 'failed';
        if (!job.cancelRequested && status !== 'completed') job.error = resultFailureCode(result);
      }, error => {
        job.status = job.cancelRequested ? (job.stopUnconfirmed?'stop_unconfirmed':'cancelling') : 'failed';
        job.error = publicCode(error?.code) ?? 'agent_turn_failed';
      }).finally(() => {
        clearTimeout(job.timer); job.finishedAt = new Date().toISOString(); active.delete(sessionId);
      });
      job.timer = setTimeout(() => {
        job.timeoutRequested = true;
        api.cancel(job.jobId).catch(error => {job.cancelError = error.message;});
      }, timeoutMs);
      job.timer.unref?.();
      return view(job);
    },
    status(jobId) { return view(requireJob(jobId)); },
    async wait(jobId) { const job=requireJob(jobId);await job.promise;return view(job); },
    timeline(sessionId) {requireSession(sessionId); return runtime.snapshot(sessionId);},
    async cancel(jobId) {
      const job = requireJob(jobId);
      if (['cancelled','timed_out'].includes(job.status)) return view(job);
      if (['completed','failed'].includes(job.status)) {
        // Completed dialogue may still own a background domain job. Do not
        // relabel the dialogue or skip its business-domain cancellation.
        try{await runtime.cancel(job.sessionId);job.domainStopConfirmed=true;job.stopUnconfirmed=false;stopUnconfirmedSessions.delete(job.sessionId);return view(job);}
        catch(error){job.domainStopConfirmed=false;job.stopUnconfirmed=true;stopUnconfirmedSessions.add(job.sessionId);throw error;}
      }
      if(cancellations.has(jobId))return cancellations.get(jobId);
      job.cancelRequested = true; job.status = 'cancelling';
      // Acknowledgement waits for the actual loop AND owned tools to settle.
      const cancellation=(async()=>{
        try{
          await runtime.cancel(job.sessionId);
          await job.promise;
          job.stopUnconfirmed=false;job.stopConfirmed=true;stopUnconfirmedSessions.delete(job.sessionId);
          job.status=job.timeoutRequested?'timed_out':'cancelled';return view(job);
        }catch(error){
          job.stopUnconfirmed=true;job.stopConfirmed=false;job.status='stop_unconfirmed';
          job.cancelError=error.message;stopUnconfirmedSessions.add(job.sessionId);throw error;
        }finally{cancellations.delete(jobId);}
      })();
      cancellations.set(jobId,cancellation);return cancellation;
    },
    closeSession(sessionId) {
      if(sessionClosures.has(sessionId))return sessionClosures.get(sessionId);
      if(!sessions.has(sessionId)) {
        if(sealedSessions.has(sessionId))return Promise.resolve({sessionId,status:'closed'});
        throw Error('session_not_found');
      }
      sealedSessions.add(sessionId);
      const closure=Promise.resolve().then(async()=>{
        const errors=[],job = active.get(sessionId);
        if(job)try{await api.cancel(job.jobId);}catch(error){errors.push(error);}
        try{await runtime.disposeSession(sessionId);sessions.delete(sessionId);}catch(error){errors.push(error);}
        if(errors.length)throw new AggregateError(errors,'session_close_failed');
        return {sessionId, status:'closed'};
      }).catch(error=>{sessionClosures.delete(sessionId);throw error;});
      sessionClosures.set(sessionId,closure);
      return closure;
    },
    close() {
      if (closePromise) return closePromise;
      closing = true;
      closePromise = (async () => {
        await Promise.allSettled([...creating]);
        const results=await Promise.allSettled([
          ...[...active.values()].map(job => api.cancel(job.jobId)),...sessionClosures.values(),
        ]);
        const errors=results.filter(result=>result.status==='rejected').map(result=>result.reason);
        try{await runtime.dispose();sessions.clear();}catch(error){errors.push(error);}
        if(errors.length)throw new AggregateError(errors,'service_close_failed');
        return {status:'closed'};
      })().catch(error=>{closePromise=null;throw error;});
      return closePromise;
    },
  };
  return api;
}
