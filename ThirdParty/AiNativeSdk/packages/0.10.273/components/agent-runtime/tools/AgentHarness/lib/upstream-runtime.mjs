// Low-level embedding, not the upstream SDK/CLI. No default provider performs
// shell, native engine, filesystem, network, or telemetry work. The caller owns
// the injected adapter and installation-approved domain plugins.
import { randomUUID } from 'node:crypto';
import { isAbsolute, resolve } from 'node:path';
import { Context } from '@deepseek-ai/cordis';
import AgentRegistry from '@deepseek-ai/dsh-agent';
import AgentLoop from '@deepseek-ai/dsh-agent-loop';
import InvariantRegistry from '@deepseek-ai/dsh-invariants';
import LlmRuntime, { LlmAdapter, createUserMessage } from '@deepseek-ai/dsh-llm';
import SessionStore, { SessionId } from '@deepseek-ai/dsh-session';
import SessionProjectionRegistry from '@deepseek-ai/dsh-session-projection';
import SystemPrompt from '@deepseek-ai/dsh-system-prompt';
import ToolRuntime from '@deepseek-ai/dsh-tools';
import * as AgentInvariant from '@deepseek-ai/dsh-agent/invariant';
import * as LoopInvariant from '@deepseek-ai/dsh-agent-loop/invariant';
import * as ScopeInvariant from '@deepseek-ai/dsh-scope/invariant';
import * as SessionInvariant from '@deepseek-ai/dsh-session/invariant';
import * as PromptInvariant from '@deepseek-ai/dsh-system-prompt/invariant';
import * as ToolsInvariant from '@deepseek-ai/dsh-tools/invariant';
import { validatePlugins } from './plugins.mjs';
import {selectReasoningEffort, reasoningRoute} from './reasoning.mjs';
import { isMapProductPlugin } from '../plugins/map-product.mjs';
import { isMapConversationPlugin } from '../plugins/map-conversation.mjs';
import { isEditorPropertyPlugin } from '../plugins/editor-session-property.mjs';
import { persistenceEnabled, createPersistencePolicy, sessionBinding,
  bindingRefusal, recoverySummary, PERSISTENCE_KIND } from './persistence.mjs';

export const UPSTREAM_SOURCE_COMMIT = '639ed015397290b3745d163aafe02ffee4aa3f84';
export const UPSTREAM_PACKAGE_VERSION = '0.2.0-rc.2';

const publicContent = content => (content ?? []).filter(block =>
  block.type === 'text' || block.type === 'tool-call');
const failure = error => ({
  code: typeof error?.code === 'string' ? error.code : 'UNKNOWN',
  message: error instanceof Error ? error.message : String(error),
});
function positiveInteger(value, name, maximum) {
  if (!Number.isSafeInteger(value) || value < 1 || value > maximum) throw Error(name + '_invalid');
  return value;
}
function identity(value, name) {
  const pattern=name==='model'?/^[a-zA-Z0-9][a-zA-Z0-9_.:/-]{0,127}$/:/^[a-zA-Z0-9][a-zA-Z0-9_.:-]{0,127}$/;
  if (typeof value !== 'string' || !pattern.test(value)) throw Error(name + '_invalid');
  return value;
}

// Only this projection goes to onEvent/UI. In particular, raw attempt streams,
// reasoning, system-prompt content, and provider replay metadata stay private.
function publicEvent(event) {
  const { type, seq, timestamp } = event;
  const base = { type, seq, ...(timestamp === undefined ? {} : { timestamp }) };
  const data = event.data;
  if (type === 'assistant/message') return { ...base, data: {
    turn: data.turn, step: data.step, content: publicContent(data.message.content),
    interrupted: data.interrupted === true,
  } };
  if (type === 'assistant/attempt') return { ...base, data: {
    turn: data.turn, step: data.step, streamRecordCount: data.stream.length,
  } };
  if (type === 'request/header') return { ...base, data: {
    reason: data.reason, provider: data.header.config.provider, model: data.header.config.model,
    ...(data.header.config.reasoningEffort === undefined ? {} : {reasoningEffort: data.header.config.reasoningEffort}),
    tools: (data.header.tools ?? []).map(tool => tool.name),
  } };
  if (type === 'request/context') return { ...base, data: {} };
  if (type === 'tool/result') return { ...base, data: {
    turn: data.turn, step: data.step, callId: data.message.toolCallId,
    isError: data.message.isError === true, content: publicContent(data.message.content),
    ...(data.error === undefined ? {} : { error: data.error }),
  } };
  if (['turn/start', 'turn/end', 'step/start', 'step/end', 'tool/call'].includes(type)) return { ...base, data };
  if (type === 'user/message') return { ...base, data: {
    messageId: data.id, source: data.source.kind, content: publicContent(data.content),
  } };
  return { ...base, data: {} };
}
function publicFrame(frame) {
  if (frame.type !== 'chunk') return frame;
  const chunk = frame.chunk;
  if (chunk.type === 'text-delta' || chunk.type === 'tool-call-delta') return frame;
  if (chunk.type === 'block-start' && ['text', 'tool-call'].includes(chunk.blockType)) return frame;
  if (chunk.type === 'block-end' && ['text', 'tool-call'].includes(chunk.block.type)) return frame;
  return null;
}

/**
 * Compose the real upstream core. adapter must be supplied: an offline fixture
 * is explicitly not an LLM. plugins are trusted, validated tool containers, not
 * model-selected module paths. Public results and snapshots never return raw
 * session logs, model reasoning, rendered system prompts, or request context.
 */
export async function createUpstreamRuntime({
  projectRoot, adapter, provider = 'fixture', model = 'fixture', plugins = [],
  onEvent, maxSteps = 12, maxTokens = 8192, timeoutMs = 60_000, persistence, providerBinding, reasoningEffort,
  offlineDraftAuthoring = false, nativePreview = false, nativeEditorProperties = false,
} = {}) {
  validatePlugins(plugins,{offlineDraftAuthoring,nativePreview,nativeEditorProperties});
  const draftPlugins=plugins.filter(plugin=>isMapProductPlugin(plugin)||isMapConversationPlugin(plugin)||isEditorPropertyPlugin(plugin));
  async function domainHook(method,sessionId) {
    const receipts=await Promise.all(draftPlugins.map(plugin=>plugin[method](sessionId)));
    if(receipts.some(receipt=>receipt?.stopConfirmed!==true||receipt?.transactionSettled!==true))throw Error('map_product_settlement_unresolved');
    return receipts;
  }
  function beginDomainCancel(run,sessionId) {
    if(run?.cancelDrain)return run.cancelDrain;
    // Resolve to a receipt/error object so timer-driven cancellation never
    // creates an unhandled rejection. Awaited paths still refuse unconfirmed.
    const task=domainHook('cancelSession',sessionId).then(()=>({confirmed:true}),error=>({confirmed:false,error}));
    if(run)run.cancelDrain=task;return task;
  }
  if (typeof projectRoot !== 'string' || !isAbsolute(projectRoot)) throw Error('project_root_must_be_absolute');
  if(draftPlugins.some(plugin=>resolve(plugin.projectRoot).toLowerCase()!==resolve(projectRoot).toLowerCase()))throw Error('map_product_project_binding_mismatch');
  if (!(adapter instanceof LlmAdapter)) throw Error('upstream_llm_adapter_required');
  if (onEvent !== undefined && typeof onEvent !== 'function') throw Error('event_observer_invalid');
  identity(provider, 'provider'); identity(model, 'model');
  const defaultReasoningEffort = selectReasoningEffort(provider, model, reasoningEffort);
  positiveInteger(maxSteps, 'max_steps', 512);
  positiveInteger(maxTokens, 'max_tokens', 131_072);
  positiveInteger(timeoutMs, 'timeout_ms', 3_600_000);
  if(providerBinding !== undefined && (typeof providerBinding !== 'string' || !providerBinding || providerBinding.length > 1024)) throw Error('provider_binding_invalid');
  const durable = persistenceEnabled(persistence);
  const storage = durable ? await createPersistencePolicy(resolve(projectRoot)) : null;
  const cwd = storage?.cwd ?? resolve(projectRoot);
  const bindingFor = (route,selectedModel,selectedTokens=maxTokens) => sessionBinding({projectRoot:cwd,
    provider:route,model:selectedModel,plugins,maxSteps,maxTokens:selectedTokens,timeoutMs,
    upstreamVersion:UPSTREAM_PACKAGE_VERSION,providerBinding});
  const currentBinding = bindingFor(provider,model);
  const ctx = new Context();
  const sessions = new Map(), runs = new Map(), pendingCreates = new Set();
  const observerTasks = new Set(), observerErrors = [];
  let state = 'active', disposal;

  function publish(event) {
    if (!onEvent) return;
    try {
      const task = Promise.resolve(onEvent(structuredClone(event)));
      observerTasks.add(task);
      void task.catch(error => { observerErrors.push(error); }).finally(() => observerTasks.delete(task));
    } catch (error) { observerErrors.push(error); }
  }
  async function flushObservers() {
    while (observerTasks.size) await Promise.allSettled([...observerTasks]);
    if (observerErrors.length) throw new AggregateError(observerErrors.splice(0), 'event_observer_failed');
  }
  function active() { if (state !== 'active') throw Error('upstream_runtime_closed'); }
  function sessionRecord(id) {
    const record = sessions.get(String(id));
    if (!record || record.disposing) throw Error('session_not_live:' + String(id));
    return record;
  }
  async function flushStorage(record) {
    if(!storage) return;
    if(record.storageError) throw Error('session_storage_failed');
    try {
      await storage.assertSafe();
      if(!await ctx.sessions.flush(record.handle.agent.session)) throw Error('session_persistence_checkpoint_missing');
    } catch(error) {
      record.storageError = failure(error);
      throw error;
    }
  }
  function snapshotOf(record) {
    const agent = record.handle.agent;
    return { sessionId: String(agent.id), status: agent.status, provider: agent.options.provider,
      model: agent.options.model, persistence: storage ? PERSISTENCE_KIND : 'in-memory-only',
      ...reasoningRoute(agent.options.provider, agent.options.model, record.reasoningEffort),
      ...(record.recovery ? {recovery:structuredClone(record.recovery)} : {}),
      ...(record.storageError ? {storageStatus:'failed'} : {}),
      events: structuredClone(agent.session.snapshotEvents().map(publicEvent)) };
  }
  function cancelRun(agent, run, reason) {
    if (run && !run.budgetExceeded) run.budgetExceeded = reason;
    beginDomainCancel(run,String(agent.id));
    if (agent.status !== 'running') {
      if(run) run.cancelledBeforeStart=true;
      return !!run;
    }
    agent.cancel({ kind: 'hook', reason });
    return true;
  }

  try {
    await ctx.plugin(LlmRuntime);
    await ctx.plugin(SessionStore);
    if(storage) {
      const {default:JsonlSessionPersistence} = await import('@deepseek-ai/dsh-session-persistence-jsonl');
      await ctx.plugin(JsonlSessionPersistence,{root:storage.root,compression:'none'});
    }
    await ctx.plugin(SessionProjectionRegistry);
    await ctx.plugin(SystemPrompt, { includeHarnessIdentity: false, includeRuntimeContext: false,
      personaPrefix: 'Use only the registered tools. Do not claim unverified native engine execution.' });
    await ctx.plugin(ToolRuntime, { mode: 'native' });
    await ctx.plugin(AgentRegistry);
    await ctx.plugin(InvariantRegistry, { enabled: true });
    for (const companion of [SessionInvariant, AgentInvariant, ScopeInvariant, PromptInvariant, ToolsInvariant, LoopInvariant]) {
      await ctx.plugin(companion);
    }
    ctx.on('session/event', (session, event) => {
      const run = runs.get(String(session.id));
      if (run && event.type === 'step/start') run.steps += 1;
      publish({ type: 'session.event', sessionId: String(session.id), event: publicEvent(event) });
    });
    ctx.on('agent/status', ({ agent, status }) => publish({ type: 'session.status', sessionId: String(agent.id), status }));
    ctx.on('agent/assistant-stream', ({ agent, frame }) => {
      const safe = publicFrame(frame);
      if (safe) publish({ type: 'assistant.stream', sessionId: String(agent.id), frame: safe });
    });
    ctx.on('agent/error', ({ agent, error }) => {
      const normalized = failure(error);
      runs.get(String(agent.id))?.errors.push(normalized);
      publish({ type: 'session.error', sessionId: String(agent.id), error: normalized });
    });
    ctx.on('agent/pre-step', ({ agent }, next) => {
      const run = runs.get(String(agent.id));
      if (run && run.steps >= run.maxSteps) {
        cancelRun(agent, run, 'max_steps');
        return { kind: 'reject' };
      }
      return next();
    }, { prepend: true });
    ctx.on('agent/request', async ({agent}, next) => {
      const config = await next(), run = runs.get(String(agent.id));
      // One host-admitted selection applies to every tool continuation in this
      // turn. It is logged by upstream request/header, never injected in text.
      return run?.reasoningEffort === undefined ? config : {...config, reasoningEffort: run.reasoningEffort};
    }, { prepend: true });
    ctx.llm.registerAdapter([provider], adapter);
    for (const plugin of plugins) {
      await ctx.plugin({ name: 'ai-native-' + plugin.id, inject: ['tools'], apply(pluginCtx) {
        for (const tool of plugin.tools) pluginCtx.tools.register({
          name: tool.name, description: tool.description, parameters: structuredClone(tool.parameters),
          output: { schema: structuredClone(tool.outputSchema ?? {}), render: (_args, value) =>
            [{ type: 'text', text: typeof value === 'string' ? value : JSON.stringify(value) }] },
          execute: (args, exec) => {
            exec.signal.throwIfAborted();
            return tool.execute(args, { signal: exec.signal, sessionId: String(exec.agent.id), projectRoot: cwd });
          },
        });
      } });
    }
    await ctx.plugin(AgentLoop, { agents: [], maxParallelToolCalls: 1 });
  } catch (error) {
    try { await ctx.fiber.dispose(); } catch (cleanup) {
      throw new AggregateError([error, cleanup], 'upstream_runtime_boot_failed');
    }
    throw error;
  }

  async function createSession(options = {}) {
    active();
    if (typeof options === 'string') options = { sessionId: options };
    const id = identity(options.sessionId ?? randomUUID(), 'session_id');
    const route = identity(options.provider ?? provider, 'provider');
    const selectedModel = identity(options.model ?? model, 'model');
    const selectedTokens = positiveInteger(options.maxTokens ?? maxTokens,'max_tokens',maxTokens);
    const selectedEffort = selectReasoningEffort(route, selectedModel, options.reasoningEffort, defaultReasoningEffort);
    if(storage) await storage.assertSafe();
    active();
    const task = ctx.agents.create({ sessionId: SessionId(id), meta: { cwd,
        ...(storage ? {agentPreset:bindingFor(route,selectedModel,selectedTokens)} : {}) },
      agentOptions: { provider: route, model: selectedModel,maxTokens:selectedTokens,
        ...(selectedEffort === undefined ? {} : {reasoningEffort:selectedEffort}) } });
    pendingCreates.add(task);
    let handle;
    try {
      handle = await task;
      if (state !== 'active') throw Error('upstream_runtime_closed');
      const record = { handle, disposing: null, storageError:null, reasoningEffort:selectedEffort };
      sessions.set(id, record);
      await flushStorage(record);
      publish({ type: 'session.created', sessionId: id });
      await flushObservers();
      return { sessionId: id, status: handle.agent.status, provider: route, model: selectedModel };
    } catch (error) {
      if (handle) {
        try { await handle.dispose(); } catch (cleanup) {
          throw new AggregateError([error, cleanup], 'session_create_cleanup_failed');
        } finally {
          if (sessions.get(id)?.handle === handle) sessions.delete(id);
        }
      }
      throw error;
    } finally { pendingCreates.delete(task); }
  }

  async function prompt(id, input, options = {}) {
    active();
    const record = sessionRecord(id), agent = record.handle.agent, key = String(agent.id);
    if(record.storageError) throw Error('session_storage_failed');
    if (runs.has(key) || agent.status !== 'idle') throw Error('session_busy:' + key);
    const content = typeof input === 'string' ? [{ type: 'text', text: input }] : input;
    if (!Array.isArray(content) || !content.length || (typeof input === 'string' && !input.trim())) throw Error('prompt_empty_or_invalid');
    const selectedEffort = selectReasoningEffort(agent.options.provider, agent.options.model, options.reasoningEffort, record.reasoningEffort);
    const run = { steps: 0, maxSteps: positiveInteger(options.maxSteps ?? maxSteps, 'max_steps', maxSteps), errors: [], budgetExceeded: null,cancelledBeforeStart:false, reasoningEffort:selectedEffort };
    const duration = positiveInteger(options.timeoutMs ?? timeoutMs, 'timeout_ms', timeoutMs);
    const message = createUserMessage({ content, source: { kind: 'user' } });
    const offset = agent.session.snapshotEvents().length;
    record.reasoningEffort = selectedEffort;
    runs.set(key, run);
    const timer = setTimeout(() => cancelRun(agent, run, 'prompt_timeout'), duration);
    try {
      if(storage) {
        await flushStorage(record);
        active();sessionRecord(key);
        if(run.cancelledBeforeStart) {
          const domain=await beginDomainCancel(run,key);
          return {sessionId:key,messageId:String(message.id),status:!domain.confirmed||run.budgetExceeded?'failed':'cancelled',
            domainStopConfirmed:domain.confirmed,steps:0,budgetExceeded:run.budgetExceeded,reason:{kind:'aborted',cause:{kind:'user'}},finalResponse:'',events:[]};
        }
      }
      agent.followup(message);
      await agent.whenIdle();
      const events = agent.session.snapshotEvents().slice(offset);
      const turnEnds = events.filter(event => event.type === 'turn/end');
      const terminal = turnEnds.at(-1) ?? null;
      const calls = new Map(events.filter(event => event.type === 'tool/call').map(event => [event.data.callId, event.data.name]));
      const toolErrors = events.filter(event => event.type === 'tool/result' && event.data.message.isError).map(event => ({
        callId: event.data.message.toolCallId, name: calls.get(event.data.message.toolCallId),
        error: event.data.error ?? { code: 'TOOL_ERROR' },
      }));
      const kind = terminal?.data.reason.kind;
      let domainStopConfirmed=true;
      if(kind!=='completed'||run.budgetExceeded||toolErrors.length||run.errors.length) {
        const domain=await beginDomainCancel(run,key);domainStopConfirmed=domain.confirmed;
        if(!domain.confirmed)run.errors.push({code:'MAP_PRODUCT_STOP_UNCONFIRMED',message:'map_product_settlement_unresolved'});
      }
      const lastMessage = events.findLast(event => event.type === 'assistant/message');
      const finalResponse = (lastMessage?.data.message.content ?? []).filter(block => block.type === 'text').map(block => block.text).join('');
      await flushStorage(record);
      await flushObservers();
      // A timeout can fire while observers flush after a completed turn. Its
      // domain stop must settle before returning the later failed status.
      if(run.cancelDrain) {
        const domain=await run.cancelDrain;domainStopConfirmed=domain.confirmed;
        if(!domain.confirmed&&!run.errors.some(error=>error.code==='MAP_PRODUCT_STOP_UNCONFIRMED'))run.errors.push({code:'MAP_PRODUCT_STOP_UNCONFIRMED',message:'map_product_settlement_unresolved'});
      }
      const status = !terminal ? 'failed' : run.budgetExceeded || toolErrors.length || run.errors.length ? 'failed'
        : kind === 'completed' ? 'completed' : kind === 'aborted' ? 'cancelled' : 'failed';
      return { sessionId: key, messageId: String(message.id), status, steps: run.steps,
        turnEnd: terminal ? structuredClone(terminal.data) : null, reason: terminal ? structuredClone(terminal.data.reason) : null,
        budgetExceeded: run.budgetExceeded, toolErrors, errors: run.errors,domainStopConfirmed,
        ...(terminal ? {} : { failureCode: 'TURN_TERMINAL_MISSING' }), finalResponse,
        events: structuredClone(events.map(publicEvent)) };
    } catch(error) {
      // Storage/observer failures after an otherwise completed dialogue must
      // not leave its registered background authoring work running unreported.
      const domain=await beginDomainCancel(run,key);
      if(!domain.confirmed)throw new AggregateError([error,domain.error],'agent_turn_failed_domain_stop_unconfirmed');
      throw error;
    } finally { clearTimeout(timer); runs.delete(key); }
  }

  async function cancel(id, { keepInbox = false } = {}) {
    active();
    const record = sessionRecord(id), agent = record.handle.agent;
    const run = runs.get(String(agent.id));
    const requested = agent.status === 'running' || !!run;
    if(run && agent.status === 'idle') run.cancelledBeforeStart=true;
    agent.cancel({ kind: 'user' }, { keepInbox });
    const domain=beginDomainCancel(run,String(agent.id));
    // This acknowledges quiescence, not rollback or successful business work.
    await agent.whenIdle();
    if(!(await domain).confirmed)throw Error('map_product_settlement_unresolved');
    await flushStorage(record);
    await flushObservers();
    const terminal = agent.session.snapshotEvents().findLast(event => event.type === 'turn/end');
    return { sessionId: String(agent.id), requested, quiescent: agent.status === 'idle',
      status: agent.status, reason: terminal ? structuredClone(terminal.data.reason) : null };
  }
  async function listSessions() {
    active();
    if(sessions.size > 128) throw Error('session_list_limit_exceeded');
    if(!storage) return [...sessions.values()].map(record => {
      const agent = record.handle.agent;
      return {sessionId:String(agent.id),provider:agent.options.provider,model:agent.options.model,
        live:true,resumeAllowed:false,reason:'persistence_disabled'};
    });
    const directories = await storage.assertSafe();
    const stored = await ctx.sessionPersistence.list();
    const after = await storage.assertSafe();
    if(JSON.stringify(directories)!==JSON.stringify(after)) throw Error('session_list_changed_retry');
    if(stored.length !== directories.length) throw Error('session_list_unreadable_log');
    if(new Set(stored.map(entry=>String(entry.header.id))).size !== stored.length) throw Error('session_list_duplicate_id');
    if(stored.length > 128) throw Error('session_list_limit_exceeded');
    return stored.map(({header}) => {
      const reason = bindingRefusal(header,{projectRoot:cwd,binding:currentBinding});
      return {sessionId:String(header.id),provider:reason ? null : provider,model:reason ? null : model,
        live:sessions.has(String(header.id)),resumeAllowed:!reason && !sessions.has(String(header.id)),
        reason:reason ?? (sessions.has(String(header.id)) ? 'session_already_live' : null)};
    }).sort((a,b)=>a.sessionId.localeCompare(b.sessionId));
  }
  async function resumeSession(id) {
    active();
    if(!storage) throw Error('persistence_disabled');
    const key = identity(id,'session_id');
    if(sessions.has(key)) throw Error('session_already_live:' + key);
    await storage.assertSafe();
    const stored = await ctx.sessionPersistence.stat(SessionId(key));
    if(!stored) throw Error('persisted_session_not_found:' + key);
    const reason = bindingRefusal(stored.header,{projectRoot:cwd,binding:currentBinding});
    if(reason) throw Error(reason);
    if(stored.sizeBytes > 64 * 1024 * 1024) throw Error('session_restore_size_limit');
    const reader = await ctx.sessionPersistence.open(SessionId(key),'read');
    let recovery, selectedEffort;
    try {
      const refusal = bindingRefusal(reader.header,{projectRoot:cwd,binding:currentBinding});
      if(refusal) throw Error(refusal);
      const events = (await reader.read()).events;
      recovery = recoverySummary(events);
      const persisted = events.findLast(event => event.type === 'request/header')?.data?.header?.config;
      // Effort is a non-authority user preference: old bindings stay resumable.
      // Missing legacy values use the current trusted default, never replay.
      selectedEffort = selectReasoningEffort(provider, model, persisted?.reasoningEffort, defaultReasoningEffort);
    } finally {await reader.close();}
    active();
    const task = ctx.agents.resume({resumeSessionId:SessionId(key),
      agentOptions:{provider,model,maxTokens,...(selectedEffort === undefined ? {} : {reasoningEffort:selectedEffort})}, setup(_agentCtx,agent) {
        const refusal = bindingRefusal(agent.session.header,{projectRoot:cwd,binding:currentBinding});
        if(refusal) throw Error(refusal);
        // The real upstream resume already wrote interrupted-turn closers.
        // Recovery summary comes from the private cold prefix before repair.
        agent.inbox.clear(); // Fresh prompt required; never replay durable pending input.
      }});
    pendingCreates.add(task);
    let handle;
    try {
      handle = await task;
      if(state !== 'active') throw Error('upstream_runtime_closed');
      const record = {handle,disposing:null,storageError:null,recovery,reasoningEffort:selectedEffort};
      sessions.set(key,record);
      await flushStorage(record);
      publish({type:'session.resumed',sessionId:key,recovery:structuredClone(recovery)});
      await flushObservers();
      return {sessionId:key,status:handle.agent.status,provider,model,persistence:PERSISTENCE_KIND,
        ...reasoningRoute(provider,model,selectedEffort),
        recovery:structuredClone(recovery)};
    } catch(error) {
      if(handle) {
        try {await handle.dispose();} catch(cleanup) {throw new AggregateError([error,cleanup],'session_resume_cleanup_failed');}
        finally {if(sessions.get(key)?.handle === handle) sessions.delete(key);}
      }
      throw error;
    } finally {pendingCreates.delete(task);}
  }
  async function disposeSession(id) {
    const record = sessions.get(String(id));
    if (!record) return;
    record.disposing ??= (async()=>{
      record.handle.agent.cancel({kind:'user'});
      // Seal/drain external ownership immediately; waiting for the upstream
      // tool to become idle first would leave its Native start unsealed.
      const closing=await Promise.allSettled([record.handle.agent.whenIdle(),domainHook('closeSession',String(id))]);
      const errors=closing.filter(result=>result.status==='rejected').map(result=>result.reason);
      if(errors.length)throw new AggregateError(errors,'map_product_settlement_unresolved');
      await record.handle.dispose();
    })();
    try { await record.disposing; sessions.delete(String(id)); }
    catch(error) {record.disposing=null;throw error;} // Keep unresolved ownership.
    await flushObservers();
  }
  function dispose() {
    if (disposal) return disposal;
    state = 'disposing';
    disposal = (async () => {
      const errors = [];
      const settlements = await Promise.allSettled([...sessions.keys()].map(disposeSession));
      for (const result of settlements) if (result.status === 'rejected') errors.push(result.reason);
      await Promise.allSettled([...pendingCreates]);
      try {await domainHook('close');}catch(error){errors.push(error);}
      // Failed domain settlement still owns a retryable session handle. Do not
      // destroy its projection/context: a later confirmed stop must be able to
      // finish disposeSession rather than cancel an already-disposed agent.
      if (!errors.length) {
        try { await ctx.fiber.dispose(); } catch (error) { errors.push(error); }
      }
      try { await flushObservers(); } catch (error) { errors.push(error); }
      state = errors.length?'dispose_failed':'disposed';
      if (errors.length) throw new AggregateError(errors, 'upstream_runtime_dispose_failed');
    })().catch(error=>{disposal=null;throw error;});
    return disposal;
  }
  return Object.freeze({ createSession, prompt, cancel, disposeSession,listSessions,resumeSession,
    snapshot: id => snapshotOf(sessionRecord(id)), dispose,
    upstream: Object.freeze({ sourceCommit: UPSTREAM_SOURCE_COMMIT, packageVersion: UPSTREAM_PACKAGE_VERSION,
      persistence: storage ? PERSISTENCE_KIND : 'in-memory-only', defaultShell: false, defaultExternalTelemetry: false }) });
}
