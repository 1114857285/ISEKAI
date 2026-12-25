// Host-only binding to the installed immutable generator. Model inputs cannot
// supply executable, calibration, script paths or loosen physical limits.
import {open,lstat} from 'node:fs/promises';
import {join,isAbsolute,resolve} from 'node:path';
import {createHash} from 'node:crypto';
import {safeLocalPath} from '../../RoomSketch/author-update.mjs';
const sha=bytes=>createHash('sha256').update(bytes).digest('hex');
const hash=value=>typeof value==='string'&&/^[a-f0-9]{64}$/.test(value);
const fail=code=>{throw Error('map_room_evaluation_binding_'+code);};
async function bytes(root,path,max){
  const full=await safeLocalPath(root,path),handle=await open(full,'r');
  try{
    const before=await handle.stat();if(!before.isFile()||before.size>max)fail('file_budget');
    const buffer=Buffer.alloc(before.size+1);let count=0;
    while(count<buffer.length){const part=await handle.read(buffer,count,buffer.length-count,count);if(!part.bytesRead)break;count+=part.bytesRead;}
    await safeLocalPath(root,full);const after=await handle.stat(),at=await lstat(full);
    if(count!==before.size||[after,at].some(stat=>!stat.isFile()||stat.size!==before.size||stat.ino!==before.ino||stat.dev!==before.dev||stat.mtimeMs!==before.mtimeMs))fail('file_changed');
    return buffer.subarray(0,count);
  }finally{await handle.close();}
}
function json(raw){try{return JSON.parse(raw.toString('utf8').replace(/^\uFEFF/,''));}catch{fail('json_invalid');}}
export async function getInstalledRoomEvaluationBinding(projectRoot){
  if(typeof projectRoot!=='string'||!isAbsolute(projectRoot))fail('project_root_invalid');
  projectRoot=resolve(projectRoot);
  let rawLock;
  try{rawLock=await bytes(projectRoot,'ThirdParty/AiNativeSdk/ainative-sdk.lock.json',131072);}
  catch(error){if(error.code==='ENOENT')return null;throw error;}
  const lock=json(rawLock);
  if(lock.schema!=='ai.native.sdk.consumer_lock.v1'||!/^(?:0|[1-9]\d*)\.(?:0|[1-9]\d*)\.(?:0|[1-9]\d*)$/.test(lock.version??'')||
    lock.packagePath!==`ThirdParty/AiNativeSdk/packages/${lock.version}`||!hash(lock.packageContentSha256)||!hash(lock.projectCalibrationSha256)||
    typeof lock.projectCalibrationPath!=='string'||isAbsolute(lock.projectCalibrationPath))fail('lock_invalid');
  const root=await safeLocalPath(projectRoot,lock.packagePath),manifest=json(await bytes(projectRoot,join(root,'manifest.json'),1000000));
  if(manifest.schema!=='ai.native.sdk.package_manifest.v1'||manifest.version!==lock.version||manifest.packageContentSha256!==lock.packageContentSha256||
    !Array.isArray(manifest.files)||manifest.files.length<1||manifest.files.length>2048)fail('manifest_invalid');
  const seen=new Set();
  for(const f of manifest.files){
    if(typeof f.path!=='string'||!f.path||f.path.includes('\\')||f.path.split('/').some(part=>!part||part==='.'||part==='..')||isAbsolute(f.path)||
      !hash(f.sha256)||!Number.isSafeInteger(f.bytes)||f.bytes<0||f.bytes>32_000_000||seen.has(f.path))fail('manifest_file_invalid');
    seen.add(f.path);
  }
  if(sha(Buffer.from(manifest.files.map(f=>`${f.path}=${f.sha256}`).join('\n')))!==lock.packageContentSha256)fail('manifest_identity_mismatch');
  // Every root payload is verified, including transitive JS, knowledge and
  // asset envelopes read by compile.mjs. The separate Agent component is
  // already verified by its installed host; no publisher fallback is used.
  const payload=manifest.files.filter(f=>!f.path.startsWith('components/'));
  if(payload.reduce((sum,f)=>sum+f.bytes,0)>64_000_000)fail('payload_budget');
  let next=0;await Promise.all(Array.from({length:Math.min(8,payload.length)},async()=>{
    while(next<payload.length){const f=payload[next++],raw=await bytes(projectRoot,join(root,f.path),32_000_000);
      if(raw.length!==f.bytes||sha(raw)!==f.sha256)fail('payload_mismatch');}
  }));
  const compiler=manifest.files.find(f=>f.path==='bin/RoomSketchCompiler.exe'),compile=manifest.files.find(f=>f.path==='tools/RoomSketch/compile.mjs');
  if(!compiler||!compile)fail('generator_missing');
  const calibrationPath=await safeLocalPath(projectRoot,lock.projectCalibrationPath),calibration=await bytes(projectRoot,calibrationPath,1000000);
  if(sha(calibration)!==lock.projectCalibrationSha256)fail('calibration_mismatch');
  if(!(await bytes(projectRoot,'ThirdParty/AiNativeSdk/ainative-sdk.lock.json',131072)).equals(rawLock))fail('lock_changed');
  return Object.freeze({compilePath:join(root,compile.path),compilerPath:join(root,compiler.path),calibrationPath,
    compilerSha256:compiler.sha256,compileSha256:compile.sha256,calibrationSha256:lock.projectCalibrationSha256,
    packageVersion:lock.version,packageContentSha256:lock.packageContentSha256});
}
