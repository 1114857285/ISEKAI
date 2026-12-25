// Small, explicitly configured text/function-call bridge to Chat Completions.
// Uses the real Harness LlmAdapter vocabulary, not an alternate agent loop.
// No ambient provider discovery, redirects, model fallback, or automatic retry.
import {LlmAdapter, LlmError, ToolCallId, resolveRetryPolicy} from '@deepseek-ai/dsh-llm';
import {validateHostConfig} from './config.mjs';
import {selectReasoningEffort, supportedReasoningEfforts} from './reasoning.mjs';
import {ResponsesProvider} from './responses-provider.mjs';

const safeError = code => new LlmError(code, code);
const ensure = (condition, code) => { if (!condition) throw safeError(code); };
const object = value => value !== null && typeof value === 'object' && !Array.isArray(value);
const integer = value => Number.isSafeInteger(value) && value >= 0;
const callId = value => typeof value === 'string' && /^[a-zA-Z0-9_.:-]{1,200}$/.test(value);
const functionName = value => typeof value === 'string' && /^[a-zA-Z0-9_-]{1,128}$/.test(value);
const utf8Length = text => Buffer.byteLength(text, 'utf8');

function textOf(content, accepted) {
  ensure(Array.isArray(content), 'PROVIDER_MESSAGE_INVALID');
  ensure(content.every(block => accepted.includes(block?.type)), 'PROVIDER_CONTENT_UNSUPPORTED');
  return content.filter(block => block.type === 'text').map(block => {
    ensure(typeof block.text === 'string', 'PROVIDER_MESSAGE_INVALID'); return block.text;
  }).join('\n');
}

function messagesOf(options, profile) {
  ensure(Array.isArray(options.messages) && options.messages.length > 0, 'PROVIDER_MESSAGES_REQUIRED');
  const messages = [], pending = new Set(), used = new Set();
  if (options.system !== undefined) {
    ensure(typeof options.system === 'string', 'PROVIDER_SYSTEM_INVALID');
    messages.push({role: 'system', content: options.system});
  }
  for (const message of options.messages) {
    ensure(object(message), 'PROVIDER_MESSAGE_INVALID');
    if (message.role === 'tool') {
      const id = message.toolCallId;
      ensure(callId(id) && pending.delete(id), 'PROVIDER_TOOL_RESULT_UNMATCHED');
      messages.push({role: 'tool', tool_call_id: id, content: textOf(message.content, ['text'])});
      continue;
    }
    ensure(pending.size === 0, 'PROVIDER_TOOL_RESULTS_MISSING');
    ensure(['system', 'user', 'assistant'].includes(message.role), 'PROVIDER_ROLE_UNSUPPORTED');
    if (message.role !== 'assistant') {
      messages.push({role: message.role, content: textOf(message.content, ['text'])});
      continue;
    }
    const content = textOf(message.content, ['text', 'tool-call', 'reasoning']);
    ensure(message.source?.replayState === undefined, 'PROVIDER_OPAQUE_REPLAY_UNSUPPORTED');
    const wire = {role: 'assistant', content: content || null};
    const reasoning = message.content.filter(block => block.type === 'reasoning');
    if (reasoning.length) {
      ensure(profile.id === 'deepseek-chat', 'PROVIDER_REASONING_REPLAY_UNSUPPORTED');
      ensure((message.source?.provider === undefined || message.source.provider === profile.id) &&
        (message.source?.model === undefined || message.source.model === profile.model), 'PROVIDER_REASONING_REPLAY_ROUTE_MISMATCH');
      ensure(reasoning.every(block => typeof block.text === 'string'), 'PROVIDER_MESSAGE_INVALID');
      wire.reasoning_content = reasoning.map(block => block.text).join('');
    }
    const calls = message.content.filter(block => block.type === 'tool-call');
    if (calls.length) {
      wire.tool_calls = calls.map(block => {
        ensure(callId(block.id) && !used.has(block.id) && functionName(block.name), 'PROVIDER_TOOL_CALL_INVALID');
        ensure(typeof block.arguments === 'string', 'PROVIDER_TOOL_ARGUMENTS_INVALID');
        let args; try { args = JSON.parse(block.arguments); } catch { throw safeError('PROVIDER_TOOL_ARGUMENTS_INVALID'); }
        ensure(object(args), 'PROVIDER_TOOL_ARGUMENTS_INVALID');
        used.add(block.id); pending.add(block.id);
        return {id: block.id, type: 'function', function: {name: block.name, arguments: block.arguments}};
      });
    }
    messages.push(wire);
  }
  ensure(pending.size === 0, 'PROVIDER_TOOL_RESULTS_MISSING');
  return messages;
}

function bodyOf(options, config) {
  const {provider: p, budgets: b} = config;
  ensure(options.provider === p.id && options.model === p.model, 'PROVIDER_ROUTE_NOT_CONFIGURED');
  let reasoningEffort;
  try { reasoningEffort = selectReasoningEffort(p.id, p.model, options.reasoningEffort, p.reasoningEffort); }
  catch (error) { throw safeError(error.message.toUpperCase()); }
  const tokens = options.maxTokens === undefined ? b.maxTokens : options.maxTokens;
  ensure(Number.isSafeInteger(tokens) && tokens > 0 && tokens <= b.maxTokens, 'PROVIDER_OUTPUT_BUDGET_EXCEEDED');
  const body = {model: p.model, messages: messagesOf(options, p), stream: true, stream_options: {include_usage: true},
    [p.id === 'openai-chat' ? 'max_completion_tokens' : 'max_tokens']: tokens};
  if (reasoningEffort !== undefined) {
    body.thinking = {type: reasoningEffort === 'none' ? 'disabled' : 'enabled'};
    if (reasoningEffort !== 'none') body.reasoning_effort = reasoningEffort;
  }
  if (options.temperature !== undefined) {
    ensure(Number.isFinite(options.temperature) && options.temperature >= 0 && options.temperature <= 2, 'PROVIDER_TEMPERATURE_INVALID');
    body.temperature = options.temperature;
  }
  if (options.stop !== undefined) {
    ensure(Array.isArray(options.stop) && options.stop.length > 0 && options.stop.length <= 4 && options.stop.every(item => typeof item === 'string'), 'PROVIDER_STOP_INVALID');
    body.stop = options.stop;
  }
  const tools = options.tools ?? [];
  ensure(Array.isArray(tools) && tools.length <= b.maxToolCalls, 'PROVIDER_TOOLS_BUDGET_EXCEEDED');
  const names = new Set();
  if (tools.length) body.tools = tools.map(tool => {
    ensure(functionName(tool.name) && !names.has(tool.name) && typeof tool.description === 'string' && object(tool.parameters), 'PROVIDER_TOOL_SCHEMA_INVALID');
    names.add(tool.name);
    return {type: 'function', function: {name: tool.name, description: tool.description, parameters: tool.parameters}};
  });
  let encoded;
  try { encoded = JSON.stringify(body); } catch { throw safeError('PROVIDER_REQUEST_JSON_INVALID'); }
  ensure(utf8Length(encoded) <= b.maxRequestBytes, 'PROVIDER_REQUEST_BUDGET_EXCEEDED');
  return {encoded, names, tokens};
}

function usageOf(raw) {
  ensure(object(raw) && integer(raw.prompt_tokens) && integer(raw.completion_tokens), 'PROVIDER_USAGE_INVALID');
  const cached = raw.prompt_cache_hit_tokens ?? raw.prompt_tokens_details?.cached_tokens;
  ensure(cached === undefined || integer(cached) && cached <= raw.prompt_tokens, 'PROVIDER_USAGE_INVALID');
  const reasoning = raw.completion_tokens_details?.reasoning_tokens;
  ensure(reasoning === undefined || integer(reasoning) && reasoning <= raw.completion_tokens, 'PROVIDER_USAGE_INVALID');
  const usage = {inputTokens: raw.prompt_tokens - (cached ?? 0), outputTokens: raw.completion_tokens};
  if (cached !== undefined) usage.cacheReadTokens = cached;
  if (reasoning !== undefined) usage.reasoningTokens = reasoning;
  if (raw.total_tokens !== undefined) {
    ensure(integer(raw.total_tokens) && raw.total_tokens === raw.prompt_tokens + raw.completion_tokens, 'PROVIDER_USAGE_INVALID');
    usage.totalTokens = raw.total_tokens;
  }
  return usage;
}

function abortable(promise, signal) {
  if (signal.aborted) return Promise.reject(safeError('ABORTED'));
  return new Promise((resolve, reject) => {
    const abort = () => reject(safeError('ABORTED'));
    signal.addEventListener('abort', abort, {once: true});
    Promise.resolve(promise).then(resolve, reject).finally(() => signal.removeEventListener('abort', abort));
  });
}

/** Credential/fetch hooks are trusted launch/test injection, never tool inputs. */
export function createConfiguredProvider(config, {resolveCredential = name => process.env[name], fetchImpl = globalThis.fetch} = {}) {
  const validated = validateHostConfig(config);
  ensure(typeof resolveCredential === 'function' && typeof fetchImpl === 'function', 'PROVIDER_DEPENDENCY_INVALID');
  // The launch seam deliberately requires synchronous selected-env resolution;
  // startup must refuse a missing credential, not wait until the first prompt.
  let key;
  try { key = resolveCredential(validated.provider.apiKeyEnv); }
  catch { throw safeError('PROVIDER_CREDENTIAL_RESOLUTION_FAILED'); }
  if (key && typeof key.then === 'function') {
    Promise.resolve(key).catch(() => {});
    throw safeError('PROVIDER_CREDENTIAL_RESOLUTION_FAILED');
  }
  ensure(typeof key === 'string' && key.trim().length > 0, 'MISSING_CREDENTIAL');
  ensure(key.length <= 8192 && !/[\r\n\x00-\x20\x7F-\uFFFF]/.test(key), 'INVALID_CREDENTIAL');
  const dependencies = {resolveCredential: () => key, fetchImpl};
  return validated.provider.protocol === 'responses' ? new ResponsesProvider(validated, dependencies)
    : new ConfiguredChatProvider(validated, dependencies.resolveCredential, fetchImpl);
}

class ConfiguredChatProvider extends LlmAdapter {
  #config; #resolveCredential; #fetch;
  constructor(config, resolveCredential, fetchImpl) { super(); this.#config = config; this.#resolveCredential = resolveCredential; this.#fetch = fetchImpl; }
  providerInfo(provider) { ensure(provider === this.#config.provider.id, 'PROVIDER_ROUTE_NOT_CONFIGURED'); return {id: provider, name: 'Configured Chat Completions'}; }
  providerRetryPolicy(provider) { this.providerInfo(provider); return resolveRetryPolicy({mode: 'normal', maxRetries: 0}); }
  async listModels(provider) { return [await this.resolveModel(provider, this.#config.provider.model)]; }
  async resolveModel(provider, model, signal) {
    ensure(!signal?.aborted, 'ABORTED');
    ensure(provider === this.#config.provider.id && model === this.#config.provider.model, 'PROVIDER_ROUTE_NOT_CONFIGURED');
    const efforts = supportedReasoningEfforts(provider, model);
    return {provider, id: model, name: model, inputModalities: ['text'], defaultMaxTokens: this.#config.budgets.maxTokens,
      ...(efforts.length ? {reasoning: {efforts: efforts.map(id => ({id, name: id})), defaultEffort: this.#config.provider.reasoningEffort}} : {})};
  }
  async *stream(options) {
    // Validate all caller-controlled input before even resolving one credential.
    const {encoded, names, tokens} = bodyOf(options, this.#config);
    const consumer = new AbortController();
    const signal = options.signal ? AbortSignal.any([options.signal, consumer.signal]) : consumer.signal;
    ensure(!signal.aborted, 'ABORTED');
    let timedOut = false, reader, body;
    const timer = setTimeout(() => { timedOut = true; consumer.abort(); }, this.#config.budgets.timeoutMs);
    try {
      let key;
      try { key = await abortable(this.#resolveCredential(this.#config.provider.apiKeyEnv), signal); }
      catch (error) { if (signal.aborted) throw error; throw safeError('PROVIDER_CREDENTIAL_RESOLUTION_FAILED'); }
      ensure(typeof key === 'string' && key.trim().length > 0, 'MISSING_CREDENTIAL');
      ensure(key.length <= 8192 && !/[\r\n\x00-\x20\x7F-\uFFFF]/.test(key), 'INVALID_CREDENTIAL');
      const response = await abortable(this.#fetch(this.#config.provider.endpoint, {
        method: 'POST', redirect: 'error', signal, body: encoded,
        headers: {'content-type': 'application/json', accept: 'text/event-stream', authorization: 'Bearer ' + key},
      }), signal);
      body = response.body;
      key = undefined;
      ensure(!signal.aborted, 'ABORTED');
      if (!response.ok) {
        await response.body?.cancel().catch(() => {});
        // Never retain raw provider error bodies, headers, URL, or chained cause.
        throw new LlmError('PROVIDER_HTTP_REJECTED', 'PROVIDER_HTTP_REJECTED', {status: response.status});
      }
      ensure(response.headers.get('content-type')?.split(';')[0].trim().toLowerCase() === 'text/event-stream', 'PROVIDER_STREAM_TYPE_INVALID');
      ensure(response.body, 'PROVIDER_STREAM_BODY_MISSING');
      reader = response.body.getReader();
      const decoder = new TextDecoder('utf-8', {fatal: true});
      let bytes = 0, line = '', data = [], done = false, reason, usage, sequence = 0;
      const blocks = new Map(), calls = new Map(), seenIds = new Set();
      const stateBlock = (key, type) => {
        let block = blocks.get(key);
        if (!block) { block = {index: sequence++, type, text: ''}; blocks.set(key, block); }
        return block;
      };
      const consume = raw => {
        if (raw === '[DONE]') { ensure(!done, 'PROVIDER_DUPLICATE_TERMINAL'); done = true; return []; }
        ensure(!done, 'PROVIDER_DATA_AFTER_TERMINAL');
        let chunk; try { chunk = JSON.parse(raw); } catch { throw safeError('PROVIDER_STREAM_JSON_INVALID'); }
        ensure(object(chunk) && !chunk.error, 'PROVIDER_STREAM_REJECTED');
        if (chunk.model !== undefined) ensure(chunk.model === this.#config.provider.model, 'PROVIDER_RESPONSE_MODEL_MISMATCH');
        ensure(Array.isArray(chunk.choices) && chunk.choices.length <= 1, 'PROVIDER_CHOICES_INVALID');
        if (chunk.usage != null) {
          ensure(usage === undefined, 'PROVIDER_DUPLICATE_USAGE'); usage = usageOf(chunk.usage);
          ensure(usage.outputTokens <= tokens, 'PROVIDER_OUTPUT_BUDGET_EXCEEDED');
        }
        if (!chunk.choices.length) return [];
        const choice = chunk.choices[0], delta = choice.delta ?? {}, out = [];
        ensure(choice.index === 0 && object(delta), 'PROVIDER_CHOICE_INVALID');
        if (choice.finish_reason != null) {
          ensure(reason === undefined && ['stop', 'tool_calls', 'length'].includes(choice.finish_reason), 'PROVIDER_FINISH_INVALID');
          reason = choice.finish_reason;
        } else ensure(reason === undefined, 'PROVIDER_DATA_AFTER_FINISH');
        ensure(delta.role === undefined || delta.role === 'assistant', 'PROVIDER_DELTA_ROLE_INVALID');
        for (const [field, type] of [['content', 'text'], ['reasoning_content', 'reasoning']]) {
          if (delta[field] == null || delta[field] === '') continue;
          ensure(typeof delta[field] === 'string', 'PROVIDER_CONTENT_INVALID');
          if (type === 'reasoning') ensure(this.#config.provider.id === 'deepseek-chat', 'PROVIDER_REASONING_UNSUPPORTED');
          const block = stateBlock(type, type);
          if (!block.started) { block.started = true; out.push({type: 'block-start', index: block.index, blockType: type}); }
          block.text += delta[field];
          out.push({type: type === 'text' ? 'text-delta' : 'reasoning-delta', index: block.index, text: delta[field]});
        }
        if (delta.tool_calls !== undefined) {
          ensure(Array.isArray(delta.tool_calls), 'PROVIDER_TOOL_DELTA_INVALID');
          for (const item of delta.tool_calls) {
            ensure(object(item) && integer(item.index) && item.index < this.#config.budgets.maxToolCalls, 'PROVIDER_TOOL_BUDGET_EXCEEDED');
            let block = calls.get(item.index);
            if (!block) {
              ensure(callId(item.id) && !seenIds.has(item.id) && item.type === 'function', 'PROVIDER_TOOL_ID_INVALID');
              block = {index: sequence++, type: 'tool-call', id: item.id, name: '', arguments: ''};
              calls.set(item.index, block); blocks.set('tool-' + item.index, block); seenIds.add(item.id);
              out.push({type: 'block-start', index: block.index, blockType: 'tool-call'});
            } else ensure(item.id === undefined || item.id === block.id, 'PROVIDER_TOOL_ID_CHANGED');
            ensure(item.type === undefined || item.type === 'function', 'PROVIDER_TOOL_TYPE_INVALID');
            ensure(object(item.function), 'PROVIDER_TOOL_DELTA_INVALID');
            const name = item.function.name ?? '', args = item.function.arguments ?? '';
            ensure(typeof name === 'string' && typeof args === 'string', 'PROVIDER_TOOL_DELTA_INVALID');
            block.name += name; block.arguments += args;
            out.push({type: 'tool-call-delta', index: block.index, id: ToolCallId(block.id), ...(name ? {name: block.name} : {}), argumentsDelta: args});
          }
        }
        return out;
      };
      const parseLine = input => {
        const current = input.replace(/\r$/, '');
        if (current === '') {
          const payload = data.join('\n'); data = [];
          return payload ? consume(payload) : [];
        }
        if (current.startsWith('data:')) data.push(current.slice(5).replace(/^ /, ''));
        return [];
      };
      while (!done) {
        const next = await abortable(reader.read(), signal);
        if (next.done) { line += decoder.decode(); break; }
        bytes += next.value.byteLength;
        ensure(bytes <= this.#config.budgets.maxResponseBytes, 'PROVIDER_RESPONSE_BUDGET_EXCEEDED');
        line += decoder.decode(next.value, {stream: true});
        let boundary;
        while ((boundary = line.indexOf('\n')) !== -1) {
          const current = line.slice(0, boundary); line = line.slice(boundary + 1);
          for (const chunk of parseLine(current)) yield chunk;
        }
      }
      // A transport close alone must never count as a completed model response.
      ensure(done && reason !== undefined, 'PROVIDER_STREAM_INCOMPLETE');
      ensure(blocks.size > 0, 'EMPTY_RESPONSE');
      ensure((reason === 'tool_calls') === (calls.size > 0) || reason === 'length', 'PROVIDER_FINISH_CONTENT_MISMATCH');
      for (const block of blocks.values()) {
        if (block.type === 'tool-call') {
          ensure(functionName(block.name) && names.has(block.name), 'PROVIDER_TOOL_NOT_ADVERTISED');
          let args; try { args = JSON.parse(block.arguments); } catch { throw safeError('PROVIDER_TOOL_ARGUMENTS_INVALID'); }
          ensure(object(args), 'PROVIDER_TOOL_ARGUMENTS_INVALID');
        }
      }
      // Delay all tool block completion until the complete, validated SSE terminal.
      for (const block of blocks.values()) yield {type: 'block-end', index: block.index, block: block.type === 'tool-call'
        ? {type: block.type, id: ToolCallId(block.id), name: block.name, arguments: block.arguments}
        : {type: block.type, text: block.text}};
      if (usage !== undefined) yield {type: 'usage', usage}; // Unknown remains absent, never fake zero.
      yield {type: 'finish', reason: {kind: reason === 'tool_calls' ? 'tool-calls' : reason === 'length' ? 'max-tokens' : 'stop'}};
    } catch (error) {
      if (timedOut) throw safeError('TIMEOUT');
      if (options.signal?.aborted || consumer.signal.aborted) throw safeError('ABORTED');
      if (error instanceof LlmError) throw error;
      throw safeError('PROVIDER_TRANSPORT_FAILED');
    } finally {
      clearTimeout(timer); consumer.abort();
      try { if (reader) await reader.cancel(); else await body?.cancel(); } catch { /* settled transport cleanup is not a new result */ }
      reader?.releaseLock();
    }
  }
}
