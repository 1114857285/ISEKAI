import {resolve} from 'node:path';
import {parseLaunchOptions} from './launch-options.mjs';

// A human-owned chat launcher may select an approved catalog. This is not a
// model/protocol argument and never enables arbitrary modules or scripts.
export function parseChatLaunchOptions(args){
  if(!Array.isArray(args)||args.some(value=>typeof value!=='string'||!value.trim()))throw Error('chat_launch_options_invalid');
  const ordinary=[];let mapCatalogPath;
  for(let index=0;index<args.length;index++){
    if(args[index]!=='--map-catalog'){ordinary.push(args[index]);continue;}
    const value=args[++index];
    if(mapCatalogPath!==undefined||typeof value!=='string'||!value.trim()||value.startsWith('--'))throw Error('chat_map_launch_options_invalid');
    mapCatalogPath=resolve(value);
  }
  const options=parseLaunchOptions(ordinary);
  if(mapCatalogPath===undefined)return options;
  if(options.mode!=='configured')throw Error('chat_map_config_check_not_authorized');
  if(!ordinary.includes('--project-root')||!options.projectRoot)throw Error('chat_map_explicit_project_root_required');
  return {...options,mapCatalogPath};
}
