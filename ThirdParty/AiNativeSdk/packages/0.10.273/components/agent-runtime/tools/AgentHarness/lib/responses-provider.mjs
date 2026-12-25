// Responses API bridge. Only trusted registered function tools are advertised.
// Stateless native output (including encrypted reasoning/phase) stays in the
// upstream adapter-private replay envelope, never public text or diagnostics.
import { createHash } from 'node:crypto';
import { LlmAdapter, LlmError, ToolCallId } from '@deepseek-ai/dsh-llm';

const REPLAY_KIND = 'openai-responses-v1';
const SAFE_FAILURE = Symbol('responses-safe-failure');
const fail = (code, status) => Object.assign(new LlmError(code, code, status === undefined ? undefined : { status }), { [SAFE_FAILURE]: true });
const object = value => value !== null && typeof value === 'object' && !Array.isArray(value);
const hash = value => createHash('sha256').update(JSON.stringify(value)).digest('hex');
const nonempty = value => typeof value === 'string' && value.length > 0;

function canonicalOutput(output, tools, maxToolCalls) {
  if (!Array.isArray(output)) throw fail('responses_output_invalid');
  const blocks = [], calls = new Set();
  for (const item of output) {
    if (!object(item) || !nonempty(item.id)) throw fail('responses_output_invalid');
    if (item.type === 'reasoning') {
      if (!nonempty(item.encrypted_content)) throw fail('responses_reasoning_replay_missing');
      continue;
    }
    if (item.type === 'message') {
      if (item.role !== 'assistant' || !Array.isArray(item.content)) throw fail('responses_output_invalid');
      for (const part of item.content) {
        if (part.type === 'refusal') throw fail('responses_refusal');
        if (part.type !== 'output_text' || typeof part.text !== 'string') throw fail('responses_output_unsupported');
        blocks.push({ type: 'text', text: part.text });
      }
      continue;
    }
    if (item.type !== 'function_call') throw fail('responses_output_unsupported');
    if (!nonempty(item.call_id) || !nonempty(item.name) || typeof item.arguments !== 'string' || calls.has(item.call_id))
      throw fail('responses_function_call_invalid');
    if (tools && !tools.has(item.name)) throw fail('responses_tool_not_registered');
    calls.add(item.call_id);
    if (calls.size > maxToolCalls) throw fail('responses_tool_call_budget_exceeded');
    try { if (!object(JSON.parse(item.arguments))) throw new Error(); } catch { throw fail('responses_function_arguments_invalid'); }
    blocks.push({ type: 'tool-call', id: ToolCallId(item.call_id), name: item.name, arguments: item.arguments });
  }
  return blocks;
}

function textContent(content) {
  if (!Array.isArray(content) || content.some(block => block.type !== 'text' || typeof block.text !== 'string'))
    throw fail('responses_input_content_unsupported');
  return content.map(block => block.text).join('\n');
}

function inputHistory(options, config) {
  const input = [], pending = new Set(), seenCalls = new Set();
  const appendCall = call => {
    if (seenCalls.has(call.call_id)) throw fail('responses_input_tool_call_duplicate');
    seenCalls.add(call.call_id); pending.add(call.call_id);
  };
  if (options.system !== undefined) input.push({ role: 'system', content: textContent([{ type: 'text', text: options.system }]) });
  for (const message of options.messages ?? []) {
    if (!object(message)) throw fail('responses_input_invalid');
    if (message.role === 'tool') {
      if (!nonempty(message.toolCallId) || !pending.has(message.toolCallId)) throw fail('responses_input_tool_result_orphan');
      pending.delete(message.toolCallId);
      input.push({ type: 'function_call_output', call_id: message.toolCallId, output: textContent(message.content) });
    } else if (message.role === 'assistant') {
      if (pending.size) throw fail('responses_input_tool_result_missing');
      const replay = message.source?.replayState;
      if (replay !== undefined) {
        const native = replay?.response;
        if (native?.kind !== REPLAY_KIND || native.provider !== config.provider.id || native.model !== config.provider.model)
          throw fail('responses_replay_route_mismatch');
        const blocks = canonicalOutput(native.output, null, config.budgets.maxToolCalls);
        if (native.contentHash !== hash(message.content) || native.contentHash !== hash(blocks))
          throw fail('responses_replay_content_mismatch');
        for (const item of native.output) if (item.type === 'function_call') appendCall(item);
        input.push(...structuredClone(native.output));
      } else {
        if (message.source?.provider === config.provider.id && message.source?.model === config.provider.model)
          throw fail('responses_replay_missing');
        for (const block of message.content ?? []) {
          if (block.type === 'text' && typeof block.text === 'string') input.push({ role: 'assistant', content: block.text });
          else if (block.type === 'tool-call' && nonempty(block.id) && nonempty(block.name) && typeof block.arguments === 'string') {
            try { if (!object(JSON.parse(block.arguments))) throw new Error(); } catch { throw fail('responses_input_tool_arguments_invalid'); }
            const call = { type: 'function_call', call_id: block.id, name: block.name, arguments: block.arguments };
            appendCall(call); input.push(call);
          }
          else throw fail('responses_input_content_unsupported');
        }
      }
    } else if (['system', 'developer', 'user'].includes(message.role)) {
      if (pending.size) throw fail('responses_input_tool_result_missing');
      input.push({ role: message.role, content: textContent(message.content) });
    } else throw fail('responses_input_role_unsupported');
  }
  if (pending.size) throw fail('responses_input_tool_result_missing');
  return input;
}

function usageOf(usage, maxTokens) {
  if (usage === undefined || usage === null) return undefined;
  const valid = value => Number.isSafeInteger(value) && value >= 0;
  if (!valid(usage.input_tokens) || !valid(usage.output_tokens)) throw fail('responses_usage_invalid');
  if (usage.output_tokens > maxTokens) throw fail('responses_output_token_budget_exceeded');
  const cached = usage.input_tokens_details?.cached_tokens ?? 0;
  const written = usage.input_tokens_details?.cache_write_tokens ?? 0;
  if (!valid(cached) || !valid(written) || cached + written > usage.input_tokens) throw fail('responses_usage_invalid');
  const result = { inputTokens: usage.input_tokens - cached - written, outputTokens: usage.output_tokens,
    ...(cached ? { cacheReadTokens: cached } : {}), ...(written ? { cacheWriteTokens: written } : {}) };
  if (valid(usage.total_tokens) && usage.total_tokens === usage.input_tokens + usage.output_tokens) result.totalTokens = usage.total_tokens;
  const reasoning = usage.output_tokens_details?.reasoning_tokens;
  if (reasoning !== undefined) {
    if (!valid(reasoning) || reasoning > usage.output_tokens) throw fail('responses_usage_invalid');
    result.reasoningTokens = reasoning;
  }
  return result;
}

function abortable(promise, signal) {
  signal.throwIfAborted();
  return new Promise((resolve, reject) => {
    const abort = () => reject(signal.reason);
    signal.addEventListener('abort', abort, { once: true });
    Promise.resolve(promise).then(resolve, reject).finally(() => signal.removeEventListener('abort', abort));
  });
}

async function* sseEvents(body, signal, maxBytes) {
  if (!body || typeof body.getReader !== 'function') throw fail('responses_stream_body_missing');
  const reader = body.getReader(), decoder = new TextDecoder('utf-8', { fatal: true });
  let buffer = '', bytes = 0, ended = false;
  try {
    for (;;) {
      const { value, done } = await abortable(reader.read(), signal);
      if (done) { ended = true; break; }
      bytes += value.byteLength;
      if (bytes > maxBytes) throw fail('responses_response_byte_budget_exceeded');
      try { buffer += decoder.decode(value, { stream: true }); } catch { throw fail('responses_stream_encoding_invalid'); }
      // Normalize CRLF only after complete lines; CRLF may split across reads.
      for (;;) {
        const match = /\r?\n\r?\n/.exec(buffer);
        if (!match) break;
        const event = buffer.slice(0, match.index); buffer = buffer.slice(match.index + match[0].length);
        const data = event.split(/\r?\n/).filter(line => line.startsWith('data:')).map(line => line.slice(5).trimStart()).join('\n');
        if (!data) continue;
        if (data === '[DONE]') { yield { type: '_done' }; continue; }
        let parsed;
        try { parsed = JSON.parse(data); } catch { throw fail('responses_stream_json_invalid'); }
        if (!object(parsed) || !nonempty(parsed.type)) throw fail('responses_stream_event_invalid');
        yield parsed;
      }
    }
    try { buffer += decoder.decode(); } catch { throw fail('responses_stream_encoding_invalid'); }
    if (buffer.trim()) throw fail('responses_stream_truncated_event');
  } finally {
    if (!ended) void reader.cancel().catch(() => {});
    reader.releaseLock();
  }
}

/** Only Responses function calling and text are enabled; no built-in tools. */
export class ResponsesProvider extends LlmAdapter {
  constructor(config, { resolveCredential = name => process.env[name], fetchImpl = globalThis.fetch } = {}) {
    super();
    if (config?.provider?.protocol !== 'responses' || typeof resolveCredential !== 'function' || typeof fetchImpl !== 'function')
      throw fail('responses_configuration_invalid');
    this.config = structuredClone(config); this.resolveCredential = resolveCredential; this.fetchImpl = fetchImpl;
  }
  async resolveModel(provider, model) {
    if (provider !== this.config.provider.id || model !== this.config.provider.model) throw fail('responses_model_route_mismatch');
    return { provider, id: model, name: model, defaultMaxTokens: this.config.budgets.maxTokens };
  }
  providerRetryPolicy() {
    return Object.freeze({ mode: 'normal', maxRetries: 0, retryableCodes: [],
      initialDelayMs: 0, maxDelayMs: 0, jitterRatio: 0 });
  }
  async *stream(options) {
    const { provider, budgets } = this.config;
    await this.resolveModel(options.provider, options.model);
    if (options.stop?.length || options.temperature !== undefined || options.reasoningEffort !== undefined)
      throw fail('responses_generation_option_unsupported');
    const maxTokens = options.maxTokens ?? budgets.maxTokens;
    if (!Number.isSafeInteger(maxTokens) || maxTokens < 1 || maxTokens > budgets.maxTokens) throw fail('responses_output_token_budget_invalid');
    const tools = options.tools ?? [], names = new Set();
    for (const tool of tools) {
      if (!nonempty(tool.name) || names.has(tool.name) || !object(tool.parameters) || typeof tool.description !== 'string')
        throw fail('responses_tool_schema_invalid');
      names.add(tool.name);
    }
    const request = { model: provider.model, stream: true, store: false, max_output_tokens: maxTokens,
      include: ['reasoning.encrypted_content'], input: inputHistory(options, this.config),
      tools: tools.map(tool => ({ type: 'function', name: tool.name, description: tool.description, parameters: tool.parameters, strict: false })),
      parallel_tool_calls: false };
    const serialized = JSON.stringify(request);
    if (Buffer.byteLength(serialized) > budgets.maxRequestBytes) throw fail('responses_request_byte_budget_exceeded');
    const timeout = new AbortController(), timer = setTimeout(() => timeout.abort(fail('responses_request_timeout')), budgets.timeoutMs);
    const signal = options.signal ? AbortSignal.any([options.signal, timeout.signal]) : timeout.signal;
    let response;
    try {
      signal.throwIfAborted();
      let key;
      try { key = await abortable(this.resolveCredential(provider.apiKeyEnv), signal); }
      catch { signal.throwIfAborted(); throw fail('responses_credential_unavailable'); }
      if (!nonempty(key) || /[\r\n]/.test(key)) throw fail('responses_credential_unavailable');
      try { response = await abortable(this.fetchImpl(provider.endpoint, { method: 'POST', redirect: 'error', signal,
        headers: { 'Content-Type': 'application/json', Accept: 'text/event-stream', Authorization: 'Bearer ' + key }, body: serialized }), signal); }
      catch { signal.throwIfAborted(); throw fail('responses_transport_error'); }
      if (!response.ok) { void response.body?.cancel().catch(() => {}); throw fail('responses_http_error', response.status); }
      if (!(response.headers.get('content-type') ?? '').toLowerCase().startsWith('text/event-stream'))
        throw fail('responses_content_type_invalid');
      const states = new Map(), seenCalls = new Set();
      let completed = false, finalOutput, finalUsage;
      const state = (key, kind, block) => {
        const existing = states.get(key);
        if (existing) { if (existing.kind !== kind) throw fail('responses_stream_block_conflict'); return [existing, false]; }
        const value = { index: states.size, kind, block, text: '' }; states.set(key, value); return [value, true];
      };
      for await (const event of sseEvents(response.body, signal, budgets.maxResponseBytes)) {
        if (completed) { if (event.type === '_done') continue; throw fail('responses_stream_after_terminal'); }
        if (event.type === 'error' || event.type === 'response.failed') throw fail('responses_provider_error');
        if (event.type === 'response.incomplete') throw fail('responses_incomplete');
        if (event.type === '_done') throw fail('responses_completed_terminal_missing');
        if (event.type === 'response.output_item.added' && event.item?.type === 'function_call') {
          const item = event.item;
          if (!Number.isSafeInteger(event.output_index) || !nonempty(item.call_id) || !names.has(item.name) || seenCalls.has(item.call_id))
            throw fail('responses_function_call_invalid');
          seenCalls.add(item.call_id);
          if (seenCalls.size > budgets.maxToolCalls) throw fail('responses_tool_call_budget_exceeded');
          const [s, fresh] = state('f:' + event.output_index, 'tool-call', { type: 'tool-call', id: ToolCallId(item.call_id), name: item.name, arguments: '' });
          if (!fresh) throw fail('responses_stream_block_conflict');
          if (item.arguments !== '') throw fail('responses_stream_function_start_invalid');
          yield { type: 'block-start', index: s.index, blockType: 'tool-call' };
        } else if (event.type === 'response.function_call_arguments.delta') {
          const s = states.get('f:' + event.output_index);
          if (!s || typeof event.delta !== 'string') throw fail('responses_stream_function_delta_invalid');
          s.text += event.delta;
          yield { type: 'tool-call-delta', index: s.index, id: s.block.id, name: s.block.name, argumentsDelta: event.delta };
        } else if (event.type === 'response.function_call_arguments.done') {
          const s = states.get('f:' + event.output_index);
          if (!s || typeof event.arguments !== 'string') throw fail('responses_stream_function_done_invalid');
          if (s.text !== '' && s.text !== event.arguments) throw fail('responses_stream_terminal_mismatch');
          if (s.text === '' && event.arguments !== '') {
            s.text = event.arguments;
            yield { type: 'tool-call-delta', index: s.index, id: s.block.id, name: s.block.name, argumentsDelta: event.arguments };
          }
        } else if (event.type === 'response.output_text.delta') {
          if (!Number.isSafeInteger(event.output_index) || !Number.isSafeInteger(event.content_index) || typeof event.delta !== 'string')
            throw fail('responses_stream_text_delta_invalid');
          const [s, fresh] = state('t:' + event.output_index + ':' + event.content_index, 'text', { type: 'text', text: '' });
          if (fresh) yield { type: 'block-start', index: s.index, blockType: 'text' };
          s.text += event.delta;
          yield { type: 'text-delta', index: s.index, text: event.delta };
        } else if (event.type === 'response.output_text.done') {
          if (!Number.isSafeInteger(event.output_index) || !Number.isSafeInteger(event.content_index) || typeof event.text !== 'string')
            throw fail('responses_stream_text_done_invalid');
          const [s, fresh] = state('t:' + event.output_index + ':' + event.content_index, 'text', { type: 'text', text: '' });
          if (fresh) yield { type: 'block-start', index: s.index, blockType: 'text' };
          if (s.text !== '' && s.text !== event.text) throw fail('responses_stream_terminal_mismatch');
          if (s.text === '' && event.text !== '') { s.text = event.text; yield { type: 'text-delta', index: s.index, text: event.text }; }
        } else if (event.type === 'response.completed') {
          if (event.response?.status !== 'completed') throw fail('responses_completed_status_invalid');
          if (event.response.model !== provider.model) throw fail('responses_response_model_mismatch');
          finalOutput = event.response.output;
          const blocks = canonicalOutput(finalOutput, names, budgets.maxToolCalls);
          // Terminal output is authoritative, but must agree with all streamed deltas.
          const nativeKeys = [];
          for (const [oi, item] of finalOutput.entries()) {
            if (item.type === 'function_call') nativeKeys.push('f:' + oi);
            if (item.type === 'message') for (let ci = 0; ci < item.content.length; ci++) nativeKeys.push('t:' + oi + ':' + ci);
          }
          for (let i = 0; i < blocks.length; i++) {
            const block = blocks[i], key = nativeKeys[i], [s, fresh] = state(key, block.type, block);
            if (fresh) {
              yield { type: 'block-start', index: s.index, blockType: block.type };
              if (block.type === 'text') yield { type: 'text-delta', index: s.index, text: block.text };
              else yield { type: 'tool-call-delta', index: s.index, id: block.id, name: block.name, argumentsDelta: block.arguments };
            } else if (s.text !== (block.type === 'text' ? block.text : block.arguments) ||
              (block.type === 'tool-call' && (s.block.id !== block.id || s.block.name !== block.name))) throw fail('responses_stream_terminal_mismatch');
            s.block = block;
          }
          if (states.size !== blocks.length || hash([...states.values()].map(s => s.block)) !== hash(blocks))
            throw fail('responses_stream_terminal_mismatch');
          finalUsage = usageOf(event.response.usage, maxTokens);
          completed = true;
          break;
        }
      }
      if (!completed) throw fail('responses_completed_terminal_missing');
      signal.throwIfAborted();
      const blocks = [...states.values()].map(s => s.block);
      for (const s of states.values()) yield { type: 'block-end', index: s.index, block: s.block };
      if (finalUsage) yield { type: 'usage', usage: finalUsage };
      yield { type: 'finish', reason: { kind: blocks.some(block => block.type === 'tool-call') ? 'tool-calls' : 'stop' },
        replayState: { response: { kind: REPLAY_KIND, provider: provider.id, model: provider.model,
          contentHash: hash(blocks), output: structuredClone(finalOutput) } } };
    } catch (error) {
      if (options.signal?.aborted) throw fail('responses_request_aborted');
      if (timeout.signal.aborted) throw fail('responses_request_timeout');
      if (error?.[SAFE_FAILURE]) throw error;
      throw fail('responses_stream_error');
    } finally {
      clearTimeout(timer);
      if (response?.body && !response.body.locked) void response.body.cancel().catch(() => {});
    }
  }
}
