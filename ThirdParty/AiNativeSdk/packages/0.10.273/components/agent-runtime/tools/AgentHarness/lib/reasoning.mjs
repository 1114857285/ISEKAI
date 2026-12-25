// Exact-route capabilities, not a promise that every compatible API supports
// DeepSeek controls. Unknown models retain their existing provider defaults.
const DEEPSEEK_MODELS = new Set(['deepseek-flash', 'deepseek-v4-pro']);
const EFFORTS = Object.freeze(['none', 'low', 'high', 'max']);

export function supportedReasoningEfforts(provider, model) {
  return provider === 'deepseek-chat' && DEEPSEEK_MODELS.has(model) ? [...EFFORTS] : [];
}

export function selectReasoningEffort(provider, model, requested, fallback) {
  const supported = supportedReasoningEfforts(provider, model);
  if (!supported.length) {
    if (requested !== undefined) throw Error('provider_reasoning_effort_unsupported');
    return undefined;
  }
  const selected = requested === undefined ? fallback ?? 'max' : requested;
  if (!supported.includes(selected)) throw Error('provider_reasoning_effort_invalid');
  return selected;
}

export function reasoningRoute(provider, model, selected) {
  return {reasoningEffort: selectReasoningEffort(provider, model, selected) ?? null,
    supportedReasoningEfforts: supportedReasoningEfforts(provider, model)};
}
