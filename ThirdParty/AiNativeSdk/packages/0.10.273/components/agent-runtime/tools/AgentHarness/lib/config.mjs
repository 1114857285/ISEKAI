// Trusted launch configuration. Model prompts and tool arguments cannot alter it.
import {open} from 'node:fs/promises';
import {isAbsolute} from 'node:path';
import {selectReasoningEffort} from './reasoning.mjs';

export const HOST_CONFIG_SCHEMA = 'ai.native.agent_host_config.v1';
const CONFIG_LIMIT = 64 * 1024;
const fail = code => { const error = new Error(code); error.code = code; throw error; };
const record = value => value !== null && typeof value === 'object' && !Array.isArray(value) && Object.getPrototypeOf(value) === Object.prototype;
function keys(value, allowed, required, scope) {
  if (!record(value)) fail(scope + '_invalid');
  if (Object.keys(value).some(key => !allowed.includes(key))) fail(scope + '_unknown_field');
  if (required.some(key => !Object.hasOwn(value, key))) fail(scope + '_missing_field');
}
function number(value, fallback, max, field) {
  const selected = value === undefined ? fallback : value;
  if (!Number.isSafeInteger(selected) || selected < 1 || selected > max) fail(field + '_invalid');
  return selected;
}
function endpoint(value, allowLoopback, protocol) {
  if (typeof value !== 'string' || value.length > 2048) fail('provider_endpoint_invalid');
  let url; try { url = new URL(value); } catch { fail('provider_endpoint_invalid'); }
  if (url.username || url.password || url.search || url.hash || /[\s\\]/.test(value)) fail('provider_endpoint_invalid');
  const local = ['127.0.0.1', '[::1]'].includes(url.hostname);
  if (url.protocol !== 'https:' && !(allowLoopback && local && url.protocol === 'http:')) fail('provider_endpoint_not_allowed');
  if (url.pathname.endsWith('/')) fail('provider_endpoint_must_include_operation');
  if (!url.pathname.endsWith(protocol === 'responses' ? '/responses' : '/chat/completions')) fail('provider_protocol_endpoint_mismatch');
  return url.href;
}
function freeze(value) {
  Object.freeze(value);
  for (const item of Object.values(value)) if (item && typeof item === 'object') freeze(item);
  return value;
}

/** No credential values are accepted, read, returned, or interpolated in errors. */
export function validateHostConfig(raw) {
  keys(raw, ['schema', 'provider', 'persistence', 'budgets'], ['schema', 'provider', 'persistence', 'budgets'], 'host_config');
  if (raw.schema !== HOST_CONFIG_SCHEMA) fail('host_config_schema_unsupported');
  const p = raw.provider;
  keys(p, ['id', 'model', 'protocol', 'endpoint', 'apiKeyEnv', 'approvedEndpoints', 'allowLoopback', 'reasoningEffort'], ['id', 'model', 'endpoint', 'apiKeyEnv'], 'provider_config');
  if (!['openai-responses', 'openai-chat', 'deepseek-chat', 'openai-compatible'].includes(p.id)) fail('provider_not_supported');
  const protocol = p.id === 'openai-responses' ? 'responses' : 'chat-completions';
  if (p.protocol !== undefined && p.protocol !== protocol) fail('provider_protocol_mismatch');
  if (typeof p.model !== 'string' || !/^[a-zA-Z0-9][a-zA-Z0-9_.:/-]{0,127}$/.test(p.model)) fail('provider_model_invalid');
  if (p.id === 'openai-chat' && /^gpt-6([.\-/]|$)/i.test(p.model)) fail('provider_model_requires_responses');
  let reasoningEffort;
  try { reasoningEffort = selectReasoningEffort(p.id, p.model, p.reasoningEffort); }
  catch (error) { fail(error.message); }
  if (typeof p.apiKeyEnv !== 'string' || !/^[A-Z][A-Z0-9_]{0,127}$/.test(p.apiKeyEnv)) fail('provider_credential_reference_invalid');
  if (p.allowLoopback !== undefined && typeof p.allowLoopback !== 'boolean') fail('provider_allow_loopback_invalid');
  const operation = endpoint(p.endpoint, p.allowLoopback === true, protocol);
  const known = p.id === 'openai-responses' ? ['https://api.openai.com/v1/responses'] : p.id === 'openai-chat' ? ['https://api.openai.com/v1/chat/completions']
    : p.id === 'deepseek-chat' ? ['https://api.deepseek.com/chat/completions', 'https://api.deepseek.com/v1/chat/completions'] : [];
  let approved = p.approvedEndpoints;
  if (approved !== undefined && (!Array.isArray(approved) || approved.length < 1 || approved.length > 8)) fail('provider_approved_endpoints_invalid');
  approved = approved?.map(value => endpoint(value, p.allowLoopback === true, protocol)) ?? known;
  if (!approved.includes(operation)) fail('provider_endpoint_not_approved');
  keys(raw.persistence, ['enabled'], ['enabled'], 'persistence_config');
  if (typeof raw.persistence.enabled !== 'boolean') fail('persistence_config_invalid');
  keys(raw.budgets, ['maxSteps', 'timeoutMs', 'maxTokens', 'maxRequestBytes', 'maxResponseBytes', 'maxToolCalls'], ['maxSteps', 'timeoutMs', 'maxTokens'], 'budget_config');
  const b = raw.budgets;
  const maxTokens = number(b.maxTokens, 2048, 65_536, 'max_tokens');
  // Streaming envelopes count toward the byte cap too; only scale the omitted default.
  const defaultMaxResponseBytes = Math.max(4 * 1024 * 1024, maxTokens * 512);
  return freeze({schema: HOST_CONFIG_SCHEMA, provider: {
    id: p.id, model: p.model, protocol, endpoint: operation, apiKeyEnv: p.apiKeyEnv,
    ...(reasoningEffort === undefined ? {} : {reasoningEffort}),
    approvedEndpoints: [...new Set(approved)], allowLoopback: p.allowLoopback === true,
  }, persistence: {enabled: raw.persistence.enabled}, budgets: {
    maxSteps: number(b.maxSteps, 12, 512, 'max_steps'),
    timeoutMs: number(b.timeoutMs, 60_000, 3_600_000, 'timeout_ms'),
    maxTokens,
    maxRequestBytes: number(b.maxRequestBytes, 1024 * 1024, 16 * 1024 * 1024, 'max_request_bytes'),
    maxResponseBytes: number(b.maxResponseBytes, defaultMaxResponseBytes, 32 * 1024 * 1024, 'max_response_bytes'),
    maxToolCalls: number(b.maxToolCalls, 32, 128, 'max_tool_calls'),
  }});
}

/** Read only a caller-selected absolute file, with a bounded byte allocation. */
export async function readHostConfig(path) {
  if (typeof path !== 'string' || !isAbsolute(path)) fail('host_config_path_must_be_absolute');
  let handle;
  try {
    handle = await open(path, 'r');
    const buffer = Buffer.alloc(CONFIG_LIMIT + 1);
    let count = 0;
    while (count < buffer.length) {
      const {bytesRead} = await handle.read(buffer, count, buffer.length - count, count);
      if (bytesRead === 0) break;
      count += bytesRead;
    }
    if (count > CONFIG_LIMIT) fail('host_config_too_large');
    let raw;
    try { raw = JSON.parse(buffer.subarray(0, count).toString('utf8').replace(/^\uFEFF/, '')); }
    catch { fail('host_config_json_invalid'); }
    return validateHostConfig(raw);
  } catch (error) {
    if (typeof error.code === 'string' && /^[a-z_]+$/.test(error.code)) throw error;
    fail('host_config_read_failed');
  } finally { await handle?.close(); }
}
