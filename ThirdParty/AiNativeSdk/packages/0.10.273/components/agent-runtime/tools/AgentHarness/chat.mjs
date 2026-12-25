import {fileURLToPath} from 'node:url';
import {parseChatLaunchOptions} from './lib/chat-launch-options.mjs';
import {createConfiguredSidecar,readProfileConfig} from './lib/bootstrap.mjs';
import {runChatConsole,createChatObserver} from './lib/chat-console.mjs';
import {inspectMapTaskInstallation} from './map-task-host.mjs';
import {createMapProductAdapter} from './lib/map-product-adapter.mjs';
import {createMapConversationPlugin} from './plugins/map-conversation.mjs';

export async function main(args=process.argv.slice(2)){
  const options=parseChatLaunchOptions(args);
  if(options.mode==='help'){
    process.stdout.write('node chat.mjs --config FILE [--profile NAME] [--project-root ROOT]\nMap workflow: add --map-catalog FILE and explicit --project-root ROOT.\n/new /sessions /resume ID /close /stop /quit; maps: /attach FILE /attachments /map-status\nLocal text console; not the native game chat UI.\n');return;
  }
  if(options.mode==='check'){
    const selected=await readProfileConfig(options.configPath,options.profile);
    process.stdout.write(JSON.stringify({status:'configuration_valid',profile:selected.profile,
      provider:selected.config.provider.id,model:selected.config.provider.model,apiCalled:false,credentialChecked:false})+'\n');return;
  }
  let mapConversation,sidecar;
  try{
    if(options.mapCatalogPath){
      const installation=await inspectMapTaskInstallation({projectRoot:options.projectRoot,catalogPath:options.mapCatalogPath,powershellPath:'pwsh.exe'});
      mapConversation=createMapConversationPlugin({adapter:createMapProductAdapter(installation.config),
        onProgress:event=>process.stdout.write(`\n[地图进度] ${JSON.stringify(event)}\n`)});
    }
    sidecar=await createConfiguredSidecar({...options,projectRoot:options.projectRoot??fileURLToPath(new URL('../../',import.meta.url)),
      mapConversation,onEvent:createChatObserver(process.stdout)});
    await runChatConsole(sidecar.service,{input:process.stdin,output:process.stdout,mapConversation});
  }finally{
    // Provider/config failure must not abandon an already composed map owner.
    if(!sidecar&&mapConversation)await mapConversation.close();
  }
}

if(process.argv[1]&&fileURLToPath(import.meta.url)===process.argv[1]){
  main().catch(error=>{process.stderr.write(`AI Native chat stopped: ${error.message}\n`);process.exitCode=1;});
}
