import {createUpstreamRuntime} from './lib/upstream-runtime.mjs';
import {createAgentService} from './lib/service.mjs';
import {serve} from './lib/protocol.mjs';

// Trusted application composition injects providers/plugins; model input cannot load code.
export async function createSidecar(options) {
  const runtime = await createUpstreamRuntime(options);
  const service = createAgentService(runtime, {timeoutMs:options.timeoutMs??60_000});
  return {runtime,service,serve:streams=>serve(service,streams)};
}
