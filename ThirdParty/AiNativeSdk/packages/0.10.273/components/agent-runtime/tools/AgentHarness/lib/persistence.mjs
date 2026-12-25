// Trusted deployment seam. Models cannot choose a storage path, a restore
// policy, a provider route, or a plugin set. Raw upstream logs stay private.
import { createHash } from 'node:crypto';
import { lstat, mkdir, readdir, realpath } from 'node:fs/promises';
import { join } from 'node:path';
import { interruptedTurnClosers } from '@deepseek-ai/dsh-session';

export const PERSISTENCE_KIND = 'upstream-jsonl-v1';
const CACHE_SEGMENTS = ['.codex-work', 'agent-harness', 'sessions'];

function canonical(value) {
  if (Array.isArray(value)) return value.map(canonical);
  if (value && typeof value === 'object') return Object.fromEntries(
    Object.keys(value).sort().map(key => [key, canonical(value[key])])
  );
  return value;
}

export function persistenceEnabled(option) {
  if (option === undefined || option === false) return false;
  if (!option || typeof option !== 'object' || Array.isArray(option)
    || Object.keys(option).some(key => key !== 'enabled')
    || typeof option.enabled !== 'boolean') throw Error('persistence_config_invalid');
  return option.enabled;
}

export function sessionBinding({projectRoot,provider,model,plugins,maxSteps,maxTokens,timeoutMs,upstreamVersion,providerBinding}) {
  const nativePreview=plugins.some(plugin=>plugin.tools.some(tool=>tool.executionKind==='native_preview'));
  const nativeEditorProperties=plugins.some(plugin=>plugin.tools.some(tool=>tool.executionKind==='native_editor_property'));
  const offlineDraft=plugins.some(plugin=>plugin.tools.some(tool=>tool.executionKind==='offline_draft'));
  const descriptor = { format: PERSISTENCE_KIND, projectRoot, provider, model,
    upstreamVersion, maxSteps, maxTokens, timeoutMs, providerBinding: providerBinding ?? provider,
    // Preserve exact old deployment signatures for read-only/offline-draft hosts.
    // The new controlled native permission has a separate policy identity, so a
    // session recorded without it cannot resume into a stronger tool authority.
    toolsPolicy: nativeEditorProperties?'installation-owned-editor-session-property-v1':nativePreview?'installation-owned-offline-draft-native-preview-v1':offlineDraft?
      'installation-owned-offline-draft-v1':'installation-owned-offline-read-only-v1',
    plugins: plugins.map(plugin => ({id:plugin.id, version:plugin.version,
      ...(plugin.deploymentBinding?{deploymentBinding:plugin.deploymentBinding}:{}),
      tools:plugin.tools.map(tool => ({name:tool.name,description:tool.description,
        executionKind:tool.executionKind,parameters:tool.parameters,
        outputSchema:tool.outputSchema ?? {}})).sort((a,b)=>a.name.localeCompare(b.name))
    })).sort((a,b)=>a.id.localeCompare(b.id)),
  };
  return 'ainative-harness-v1.' + createHash('sha256').update(JSON.stringify(canonical(descriptor))).digest('hex');
}

export async function createPersistencePolicy(projectRoot) {
  const cwd = await realpath(projectRoot);
  let path = cwd;
  for (const segment of CACHE_SEGMENTS) {
    path = join(path,segment);
    try { await mkdir(path,{mode:0o700}); }
    catch(error) { if(error.code !== 'EEXIST') throw error; }
    const info = await lstat(path);
    if(info.isSymbolicLink() || !info.isDirectory()) throw Error('persistence_path_not_private_directory:' + path);
  }
  const root = path;
  async function assertSafe() {
    let current = cwd;
    for (const segment of CACHE_SEGMENTS) {
      current = join(current,segment);
      const info = await lstat(current);
      if(info.isSymbolicLink() || !info.isDirectory()) throw Error('persistence_path_not_private_directory:' + current);
    }
    // Upstream's per-project/session layout is fixed. Refuse links anywhere
    // inside that small local store rather than following them outside it.
    const pending = [{path:root,depth:0}];
    let seen = 0;
    const logDirectories=[];
    while(pending.length) {
      const entry = pending.pop();
      let hasLog=false;
      for(const item of await readdir(entry.path,{withFileTypes:true})) {
        if(++seen > 4096) throw Error('persistence_store_entry_limit');
        if(item.isSymbolicLink()) throw Error('persistence_store_link_refused');
        if(item.isDirectory()) {
          if(entry.depth >= 2) throw Error('persistence_store_layout_invalid');
          pending.push({path:join(entry.path,item.name),depth:entry.depth+1});
        }
        if(item.isFile() && /^session(?:\.v[0-9]+)?\.jsonl(?:\.zstd)?$/.test(item.name)) hasLog=true;
      }
      if(hasLog) logDirectories.push(entry.path);
    }
    return logDirectories.sort();
  }
  await assertSafe();
  return Object.freeze({cwd,root,assertSafe});
}

export function bindingRefusal(header,{projectRoot,binding}) {
  if(header.cwd !== projectRoot) return 'session_project_mismatch';
  if(header.agentPreset !== binding) return 'session_capability_binding_mismatch';
  return null;
}

export function recoverySummary(events) {
  const pending = {'next-turn':0,'next-step':0};
  const unresolved = new Set();
  for(const event of events) {
    if(event.type === 'agent/inbox/spliced') {
      const data = event.data;
      pending[data.target] += (data.inserted?.length ?? 0) - (data.removedCount ?? 0);
    }
    if(event.type === 'tool/call') unresolved.add(String(event.data.callId));
    if(event.type === 'tool/result') unresolved.delete(String(event.data.message.toolCallId));
  }
  const pendingInputCount = pending['next-turn'] + pending['next-step'];
  const closers = interruptedTurnClosers(events);
  return {status:closers.length || pendingInputCount ? 'interrupted' : 'clean',
    unfinishedToolCount:unresolved.size,pendingInputCount,
    outcome:closers.length || pendingInputCount ? 'unknown' : 'recorded',
    automaticReplay:false};
}
