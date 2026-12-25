import {resolve,isAbsolute} from 'node:path';
import {fileURLToPath} from 'node:url';
import {buildRuntimeComponent,verifyRuntimeComponent} from './release/runtime-component.mjs';

export async function main(args=process.argv.slice(2),{output=process.stdout}={}){
  const options={};let check=false;
  for(let index=0;index<args.length;index++){
    const flag=args[index];if(flag==='--check'){if(check)throw Error('agent_runtime_launch_options_invalid');check=true;continue;}
    if(!['--root','--source-root','--output-root','--version','--dependency-root','--shared-tools-root'].includes(flag)||Object.hasOwn(options,flag))throw Error('agent_runtime_launch_options_invalid');
    const value=args[++index];if(!value||value.startsWith('--'))throw Error('agent_runtime_launch_options_invalid');options[flag]=value;
  }
  let report;
  if(check){if(Object.keys(options).join(',')!=='--root'||!isAbsolute(options['--root']??''))throw Error('agent_runtime_check_root_required');report=await verifyRuntimeComponent({root:options['--root']});}
  else{
    if(options['--root']||!isAbsolute(options['--source-root']??'')||!isAbsolute(options['--output-root']??'')||!options['--version'])throw Error('agent_runtime_build_arguments_invalid');
    report=await buildRuntimeComponent({sourceRoot:options['--source-root'],outputRoot:options['--output-root'],version:options['--version'],dependencyRoot:options['--dependency-root'],sharedToolsRoot:options['--shared-tools-root']});
  }
  output.write(JSON.stringify(report)+'\n');return report;
}
if(process.argv[1]&&fileURLToPath(import.meta.url)===resolve(process.argv[1]))main().catch(error=>{
  process.stdout.write(JSON.stringify({schema:'ai.native.agent_runtime_verification.v1',status:'failed',error:String(error.message),apiCalled:false,nativeStarted:false})+'\n');process.exitCode=1;
});
