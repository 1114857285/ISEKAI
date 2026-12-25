import {resolve} from 'node:path';

// Local application options, never model/tool parameters. No arbitrary modules.
export function parseLaunchOptions(args,{allowFixture=false}={}){
  if(args.length===1&&args[0]==='--help')return {mode:'help'};
  if(allowFixture&&args.length===1&&args[0]==='--fixture-demo')return {mode:'fixture'};
  const values={};
  for(let index=0;index<args.length;index+=2){
    const key=args[index],value=args[index+1];
    if(!['--config','--check-config','--profile','--project-root'].includes(key)||
      value===undefined||value.startsWith('--')||Object.hasOwn(values,key))throw Error('host_launch_options_invalid');
    values[key]=value;
  }
  if(Boolean(values['--config'])===Boolean(values['--check-config']))throw Error('host_explicit_config_required');
  return {mode:values['--check-config']?'check':'configured',configPath:resolve(values['--config']??values['--check-config']),
    profile:values['--profile'],...(values['--project-root']?{projectRoot:resolve(values['--project-root'])}:{})};
}
