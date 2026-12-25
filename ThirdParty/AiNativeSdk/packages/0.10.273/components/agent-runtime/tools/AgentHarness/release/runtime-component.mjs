// Publisher-owned offline component. No package manager, shell, provider, or
// project mutation is executed by this module. Installed dependencies are
// supplied from an ignore-scripts frozen-lockfile staging install.
import {createHash} from 'node:crypto';
import {open,writeFile,lstat,realpath,readdir,mkdir} from 'node:fs/promises';
import {resolve,join,dirname,relative,isAbsolute,sep,extname} from 'node:path';
import {pathToFileURL} from 'node:url';

export const MANIFEST_NAME='agent-runtime.manifest.json';
export const RUNTIME_SCHEMA='ai.native.agent_runtime_component.v1';
const SHA=/^[a-f0-9]{64}$/, VERSION=/^\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?$/;
const sha=bytes=>createHash('sha256').update(bytes).digest('hex');
const fail=reason=>{throw Error('agent_runtime_'+reason);};
const slash=path=>path.split(sep).join('/');
const own=(object,key)=>Object.hasOwn(object,key);
const HOOKS=['preinstall','install','postinstall','prepare','prepublish'];
const ROOT_DEPENDENCIES=Object.freeze({
  '@deepseek-ai/cordis':'4.0.4','@deepseek-ai/cosmokit':'1.8.5','@deepseek-ai/schemastery':'3.18.4',
  ...Object.fromEntries(['agent','agent-loop','invariants','llm','ptc-runtime','sandbox','sandbox-policy','scope',
    'session','session-persistence','session-persistence-jsonl','session-projection','system-prompt','tools',
    'typert-protocol','user-approval'].map(name=>['@deepseek-ai/dsh-'+name,'0.2.0-rc.2'])),
});
const SOURCE_FILES=Object.freeze([
  'AgentHarness/chat.mjs','AgentHarness/sidecar.mjs','AgentHarness/map-task-host.mjs','AgentHarness/workbench-host.mjs',
  'AgentHarness/lib/bootstrap.mjs','AgentHarness/lib/chat-console.mjs','AgentHarness/lib/chat-launch-options.mjs',
  'AgentHarness/lib/config.mjs','AgentHarness/lib/launch-options.mjs','AgentHarness/lib/map-native-preview.mjs',
  'AgentHarness/lib/map-product-adapter.mjs','AgentHarness/lib/map-task-service.mjs','AgentHarness/lib/map-room-intent.mjs',
  'AgentHarness/lib/map-room-evaluation.mjs','AgentHarness/lib/map-room-evaluation-binding.mjs','AgentHarness/lib/room-proposal-storage.mjs','AgentHarness/lib/persistence.mjs',
  'AgentHarness/lib/plugins.mjs','AgentHarness/lib/protocol.mjs','AgentHarness/lib/provider.mjs','AgentHarness/lib/reasoning.mjs',
  'AgentHarness/lib/editor-property-client.mjs','AgentHarness/plugins/editor-session-property.mjs',
  'AgentHarness/lib/responses-provider.mjs','AgentHarness/lib/service.mjs','AgentHarness/lib/upstream-runtime.mjs','AgentHarness/lib/workbench-service.mjs','AgentHarness/lib/workspace-view.mjs','AgentHarness/lib/workspace-capabilities.mjs',
  'AgentHarness/plugins/map-conversation.mjs','AgentHarness/plugins/map-design.mjs','AgentHarness/plugins/map-product.mjs',
  'AgentHarness/release-runtime.mjs','AgentHarness/release/runtime-component.mjs',
  'AgentHarness/config/profiles.example.json',
  'RoomSketch/design-proposal.mjs','RoomSketch/activity-groups.mjs','RoomSketch/proposal-history.mjs',
  'RoomSketch/author-update.mjs','RoomSketch/files.mjs','RoomSketch/model.mjs','RoomSketch/vertical-model.mjs',
  'RoomSketch/purpose-outcome.mjs','RoomSketch/interior-recipes.mjs','RoomSketch/partition-design.mjs',
  'RoomSketch/secondary-space.mjs','RoomSketch/lighting-plan.mjs','RoomVerticalDesign/stair-flight.mjs',
]);
// These four reviewed semantic modules serve both the Agent and ordinary
// importer/editor. Root tools are copied from the component snapshot, never
// reread independently. The other nine modules remain the immutable SDK195
// parser/geometry closure; unrelated activity experiments are not released.
const PUBLISHER_SHARED_SOURCE_FILES=Object.freeze([
  'RoomSketch/design-proposal.mjs','RoomSketch/activity-groups.mjs','RoomSketch/interior-recipes.mjs','RoomSketch/proposal-history.mjs',
]);
const SHARED_SOURCE_FILES=Object.freeze(SOURCE_FILES.filter(path=>!path.startsWith('AgentHarness/')&&
  !PUBLISHER_SHARED_SOURCE_FILES.includes(path)));
export const COMPONENT_SOURCE_LAYOUT=Object.freeze({
  frozenSharedFiles:SHARED_SOURCE_FILES,publisherSharedFiles:PUBLISHER_SHARED_SOURCE_FILES,
  agentFiles:Object.freeze(SOURCE_FILES.filter(path=>path.startsWith('AgentHarness/'))),
});
// Koffi's root entry files forward into these already-compiled JS loaders.
// The src directory name is not evidence that a file is build-time source.
// Keep this exact execution closure; never include C++, cnoke, or trampolines.
const KOFFI_FILES=new Set(['package.json','index.js','index.cjs','indirect.js','indirect.cjs','LICENSE.txt','README.md',
  'src/koffi/index.js','src/koffi/index.cjs','src/koffi/indirect.js','src/koffi/indirect.cjs',
  'src/koffi/src/static.js','src/koffi/src/static.cjs']);
const MAX_FILE=16_777_216,MAX_TOTAL=100_663_296,MAX_FILES=5000;

export function assertSupportedRuntime({platform=process.platform,architecture=process.arch,nodeVersion=process.versions.node}={}){
  if(platform!=='win32'||architecture!=='x64')fail('platform_unsupported');
  const match=String(nodeVersion).match(/^(\d+)\.(\d+)\.(\d+)$/);
  if(!match)fail('node_version_unsupported');const major=Number(match[1]),minor=Number(match[2]);
  if(!(major>=24||(major===22&&minor>=19)))fail('node_version_unsupported');
  return {platform,architecture,nodeVersion};
}

function safeRelative(value){
  if(typeof value!=='string'||!value||value.length>1024||value.includes('\\')||isAbsolute(value)||
    value.split('/').some(part=>!part||part==='.'||part==='..'||/[\x00-\x1f:*?<>|"]/.test(part)))fail('relative_path_invalid');
  return value;
}
async function regular(path){
  for(let item=resolve(path);;item=dirname(item)){
    const stat=await lstat(item);
    if(stat.isSymbolicLink())fail('reparse_rejected');
    if(item===resolve(path)&&!stat.isFile())fail('file_required');
    if(item===dirname(item))break;
  }
}
async function bytes(path,max=MAX_FILE){
  await regular(path);const handle=await open(path,'r');
  try{
    const before=await handle.stat();if(before.size>max)fail('file_budget_exceeded');
    const buffer=Buffer.alloc(Math.min(max,before.size)+1);let count=0;
    while(count<buffer.length){const read=await handle.read(buffer,count,buffer.length-count,count);if(!read.bytesRead)break;count+=read.bytesRead;}
    if(count>max)fail('file_budget_exceeded');const after=await handle.stat();
    if(before.size!==after.size||before.mtimeMs!==after.mtimeMs||before.ino!==after.ino||count!==after.size)fail('source_changed_during_read');
    return buffer.subarray(0,count);
  }finally{await handle.close();}
}
function unquote(value){
  if(value.startsWith("'")&&value.endsWith("'"))return value.slice(1,-1).replace(/''/g,"'");
  if(value.startsWith('"')&&value.endsWith('"'))return JSON.parse(value);
  return value;
}
function mapping(line,indent){
  const pattern=new RegExp('^ {'+indent+'}(?:\'([^\']+)\'|"([^"\\n]+)"|([^ :]+)): ?(.*)$');
  const match=line.match(pattern);return match?{key:match[1]??match[2]??match[3],value:unquote(match[4])}:null;
}
function packageKey(name,version){return name+'@'+version;}
function baseVersion(value){const result=value.split('(')[0];if(!VERSION.test(result))fail('unfixed_lock_version');return result;}
// Deliberately supports only the publisher's pnpm 9 generated shapes, not
// general YAML, aliases, custom tags, repositories, or caller-selected hooks.
export function parsePinnedLock(text){
  if(typeof text!=='string'||text.length>2_000_000||!/^lockfileVersion: '9\.0'\r?$/m.test(text)||
    !/^  autoInstallPeers: false\r?$/m.test(text))fail('lock_format_unsupported');
  const result={roots:{},packages:{},snapshots:{}};let section='',record=null,group='',importer=false;
  for(const raw of text.split(/\r?\n/)){
    if(!raw||raw.startsWith('#'))continue;
    if(!raw.startsWith(' ')){section=raw.replace(/:$/,'');record=null;group='';continue;}
    if(section==='importers'){
      if(raw==='  .:'){importer=true;continue;}
      if(/^  \S/.test(raw))fail('multiple_importers_not_supported');
      const named=mapping(raw,6);
      if(named){if(own(result.roots,named.key))fail('duplicate_lock_root');record={};result.roots[named.key]=record;continue;}
      const item=mapping(raw,8);
      if(item&&record&&['specifier','version'].includes(item.key)){record[item.key]=item.value;continue;}
      if(raw==='    dependencies:')continue;
      fail('lock_importer_shape_unsupported');
    }else if(section==='packages'||section==='snapshots'){
      const named=mapping(raw,2);
      if(named){if(own(result[section],named.key))fail('duplicate_lock_package');record={dependencies:{},optionalDependencies:{}};result[section][named.key]=record;group='';continue;}
      if(!record)fail('lock_record_missing');
      const field=mapping(raw,4);
      if(field){group=field.key;
        if(group==='resolution'){
          const value=field.value.match(/^\{integrity: (sha512-[A-Za-z0-9+/]+=*)\}$/);if(!value)fail('lock_integrity_required');record.integrity=value[1];
        }else if(group==='os'||group==='cpu'){
          if(!/^\[[a-z0-9, -]+\]$/.test(field.value))fail('platform_list_invalid');record[group]=field.value.slice(1,-1).split(',').map(x=>x.trim());
        }
        continue;
      }
      const dependency=mapping(raw,6);
      if(dependency&&['dependencies','optionalDependencies'].includes(group))record[group][dependency.key]=dependency.value;
      // Package peer metadata and snapshot transitivePeerDependencies are not
      // execution hooks. Resolved closure uses the exact snapshot edges below.
    }
  }
  if(!importer||!Object.keys(result.roots).length)fail('lock_roots_missing');return result;
}
function assertRootPackage(pkg,lock){
  if(pkg.name!=='@ai-native/agent-harness'||pkg.type!=='module'||pkg.engines?.node!=='^22.19.0 || >=24.0.0')fail('root_package_unsupported');
  const dependencies=pkg.dependencies??{};
  if(JSON.stringify(Object.entries(dependencies).sort())!==JSON.stringify(Object.entries(ROOT_DEPENDENCIES).sort())||
    Object.keys(lock.roots).sort().join('\n')!==Object.keys(ROOT_DEPENDENCIES).sort().join('\n'))fail('root_dependency_allowlist_mismatch');
  for(const [name,version]of Object.entries(dependencies)){
    if(!VERSION.test(version)||lock.roots[name]?.specifier!==version||baseVersion(lock.roots[name]?.version??'')!==version)fail('root_dependency_not_pinned');
  }
  for(const hook of HOOKS)if(pkg.scripts?.[hook])fail('root_install_hook_rejected');
}
function platformMatches(pkg){return (!pkg.os||pkg.os.includes('win32'))&&(!pkg.cpu||pkg.cpu.includes('x64'));}
function expectedDependencies(lock){
  const expected=new Map(),seen=new Set();
  function visit(name,target){
    const version=baseVersion(target),key=packageKey(name,version),snapshotKey=packageKey(name,target);
    const pkg=lock.packages[key],snapshot=lock.snapshots[snapshotKey];if(!pkg?.integrity||!snapshot)fail('lock_dependency_missing');
    if(!platformMatches(pkg)||seen.has(snapshotKey))return;seen.add(snapshotKey);
    if(expected.has(name)&&expected.get(name)!==version)fail('flat_dependency_version_conflict');expected.set(name,version);
    for(const [dependency,resolvedVersion]of Object.entries({...snapshot.dependencies,...snapshot.optionalDependencies}))visit(dependency,resolvedVersion);
  }
  for(const [name,item]of Object.entries(lock.roots))visit(name,item.version);return expected;
}
async function resolveDependency(name,from,allowedRoot){
  if(!/^(?:@[a-z0-9-]+\/)?[a-z0-9._-]+$/.test(name))fail('dependency_name_invalid');
  for(let directory=resolve(from);;directory=dirname(directory)){
    const candidate=join(directory,'node_modules',name);
    try{
      const actual=await realpath(candidate),rel=relative(allowedRoot,actual);
      if(!rel||isAbsolute(rel)||rel==='..'||rel.startsWith('..'+sep))fail('dependency_outside_installation');
      const info=await lstat(actual);if(!info.isDirectory()||info.isSymbolicLink())fail('dependency_directory_invalid');return actual;
    }catch(error){if(error.code!=='ENOENT')throw error;}
    if(directory===dirname(directory))break;
  }
  fail('dependency_missing_'+name.replace(/[^a-z0-9]/gi,'_'));
}
function dependencyFile(name,path){
  if(name==='koffi')return KOFFI_FILES.has(path);
  if(path.split('/').some(piece=>['node_modules','test','tests','__tests__','doc','docs','examples','src','vendor','build'].includes(piece)))return false;
  return /(?:^|\/)(?:LICENSE|LICENCE|COPYING|NOTICE)(?:[._-].*)?$/i.test(path)||
    /^(?:README)(?:[._-].*)?$/i.test(path)||['.js','.cjs','.mjs','.json','.node','.wasm'].includes(extname(path));
}
async function walk(root,prefix='',result=[]){
  const entries=await readdir(join(root,prefix),{withFileTypes:true});entries.sort((a,b)=>a.name.localeCompare(b.name));
  for(const entry of entries){const path=prefix?prefix+'/'+entry.name:entry.name;safeRelative(path);
    if(entry.isSymbolicLink())fail('reparse_rejected');
    if(entry.isDirectory())await walk(root,path,result);else if(entry.isFile())result.push(path);else fail('special_file_rejected');
    if(result.length>MAX_FILES)fail('file_count_budget_exceeded');
  }return result;
}
function jsonBytes(value){return Buffer.from(JSON.stringify(value,null,2)+'\n');}
function assertExampleProfile(content){
  const config=JSON.parse(content),names=Object.keys(config.profiles??{}).sort();
  if(config.schema!=='ai.native.agent_host_profiles.v1'||config.defaultProfile!=='design'||names.join(',')!=='construction,design')fail('example_profile_invalid');
  for(const profile of Object.values(config.profiles)){
    const provider=profile.provider;
    if(profile.schema!=='ai.native.agent_host_config.v1'||!provider||Object.keys(provider).sort().join(',')!=='apiKeyEnv,endpoint,id,model'||
      !/^YOUR_[A-Z_]+$/.test(provider.model??'')||!/^AI_NATIVE_[A-Z_]+_API_KEY$/.test(provider.apiKeyEnv??'')||
      !['openai-responses','deepseek-chat'].includes(provider.id)||!/^https:\/\/api\.(?:openai|deepseek)\.com\//.test(provider.endpoint??''))fail('example_profile_must_be_inert');
  }
}
async function frozenSharedModules(sharedToolsRoot){
  if(!isAbsolute(sharedToolsRoot??''))fail('shared_tools_root_required');
  const root=resolve(sharedToolsRoot),manifestBytes=await bytes(join(dirname(root),'manifest.json'),2_000_000);
  const packageManifest=JSON.parse(manifestBytes);
  if(packageManifest.schema!=='ai.native.sdk.package_manifest.v1'||packageManifest.packageId!=='ai-native-foundation'||
    !VERSION.test(packageManifest.version??'')||!SHA.test(packageManifest.packageContentSha256??'')||
    !Array.isArray(packageManifest.files))fail('shared_sdk_manifest_invalid');
  const files=[],contents=new Map();
  for(const path of SHARED_SOURCE_FILES){
    const packagePath='tools/'+path,records=packageManifest.files.filter(item=>item.path===packagePath);
    if(records.length!==1||!SHA.test(records[0].sha256??'')||!Number.isSafeInteger(records[0].bytes))fail('shared_module_manifest_missing');
    const content=await bytes(join(root,path));
    if(content.length!==records[0].bytes||sha(content)!==records[0].sha256)fail('shared_module_base_hash_mismatch');
    contents.set(path,content);files.push({path:packagePath,bytes:content.length,sha256:sha(content)});
  }
  return {contents,origin:{schema:'ai.native.agent_shared_modules.v1',originKind:'frozen_sdk_tools',
    packageId:packageManifest.packageId,version:packageManifest.version,packageContentSha256:packageManifest.packageContentSha256,
    packageManifestSha256:sha(manifestBytes),files:files.sort((a,b)=>a.path.localeCompare(b.path))}};
}
async function write(root,path,content,files){
  safeRelative(path);if(content.length>MAX_FILE)fail('file_budget_exceeded');
  if(files.reduce((total,x)=>total+x.bytes,0)+content.length>MAX_TOTAL)fail('total_budget_exceeded');
  if(files.length>=MAX_FILES)fail('file_count_budget_exceeded');
  await mkdir(dirname(join(root,path)),{recursive:true});await writeFile(join(root,path),content,{flag:'wx'});
  files.push({path,bytes:content.length,sha256:sha(content)});
}
async function dependencyClosure(root,lock){
  const result=new Map(),visited=new Set(),skipped=new Set(),allowedRoot=await realpath(join(root,'node_modules'));
  async function visit(name,resolvedVersion,from){
    const version=baseVersion(resolvedVersion),key=packageKey(name,version),snapshotKey=packageKey(name,resolvedVersion);
    const locked=lock.packages[key],snapshot=lock.snapshots[snapshotKey];
    if(!locked?.integrity||!snapshot)fail('lock_dependency_missing');
    if(!platformMatches(locked)){skipped.add(key);return;}
    const directory=await resolveDependency(name,from,allowedRoot),marker=directory+'|'+snapshotKey;if(visited.has(marker))return;visited.add(marker);
    const packageBytes=await bytes(join(directory,'package.json')),pkg=JSON.parse(packageBytes);
    if(pkg.name!==name||pkg.version!==version||!platformMatches(pkg))fail('installed_dependency_mismatch');
    const installHooks=HOOKS.filter(hook=>pkg.scripts?.[hook]);
    if(installHooks.length&&!(name==='koffi'&&version==='3.1.1'&&installHooks.join(',')==='install'))fail('dependency_install_hook_rejected');
    const previous=result.get(name);if(previous&&previous.version!==version)fail('flat_dependency_version_conflict');
    if(!previous)result.set(name,{name,version,directory,pkg,packageBytes,installHooks,lockIntegrity:locked.integrity});
    for(const [dependency,target]of Object.entries(snapshot.dependencies))await visit(dependency,target,directory);
    for(const [dependency,target]of Object.entries(snapshot.optionalDependencies)){
      const optional=lock.packages[packageKey(dependency,baseVersion(target))];if(!optional)fail('optional_lock_missing');
      if(platformMatches(optional))await visit(dependency,target,directory);else skipped.add(packageKey(dependency,baseVersion(target)));
    }
  }
  for(const [name,target]of Object.entries(lock.roots))await visit(name,target.version,root);
  return {packages:[...result.values()].sort((a,b)=>a.name.localeCompare(b.name)),skipped:[...skipped].sort()};
}

export async function buildRuntimeComponent({sourceRoot,outputRoot,version,dependencyRoot,sharedToolsRoot}={}){
  assertSupportedRuntime();
  if(!isAbsolute(sourceRoot??'')||!isAbsolute(outputRoot??'')||!VERSION.test(version??''))fail('build_arguments_invalid');
  const source=resolve(sourceRoot),output=resolve(outputRoot),harness=join(source,'Tools/AgentHarness');
  const dependencies=resolve(dependencyRoot??harness);
  // Shared parsing/authoring semantics must match the frozen importer, not
  // whichever unshipped design experiment happens to exist in the checkout.
  const shared=await frozenSharedModules(sharedToolsRoot);
  const sourcePkgBytes=await bytes(join(harness,'package.json')),sourceLockBytes=await bytes(join(harness,'pnpm-lock.yaml'),2_000_000);
  if(sha(await bytes(join(dependencies,'package.json')))!==sha(sourcePkgBytes)||
    sha(await bytes(join(dependencies,'pnpm-lock.yaml'),2_000_000))!==sha(sourceLockBytes)||
    sha(await bytes(join(dependencies,'node_modules/.pnpm/lock.yaml'),2_000_000))!==sha(sourceLockBytes))fail('installed_lock_mismatch');
  const pkg=JSON.parse(sourcePkgBytes),lock=parsePinnedLock(sourceLockBytes.toString('utf8'));assertRootPackage(pkg,lock);
  const closure=await dependencyClosure(dependencies,lock);
  if(!closure.packages.some(item=>item.name==='@koromix/koffi-win32-x64'))fail('windows_prebuilt_dependency_required');
  try{await lstat(output);fail('output_must_not_exist');}catch(error){if(error.code!=='ENOENT')throw error;}
  for(let parent=dirname(output);;parent=dirname(parent)){
    try{const info=await lstat(parent);if(info.isSymbolicLink()||!info.isDirectory())fail('output_parent_invalid');}
    catch(error){if(error.code!=='ENOENT')throw error;}
    if(parent===dirname(parent))break;
  }
  // The output is newly created, not an overwrite of an installed SDK/project.
  await mkdir(output,{recursive:true});const files=[],sources=[];
  for(const path of SOURCE_FILES){const content=path.startsWith('AgentHarness/')||PUBLISHER_SHARED_SOURCE_FILES.includes(path)?
    await bytes(join(source,'Tools',path)):shared.contents.get(path);
    if(path==='AgentHarness/config/profiles.example.json')assertExampleProfile(content);
    await write(output,'tools/'+path,content,files);sources.push('tools/'+path);
  }
  await write(output,'tools/AgentHarness/package.json',jsonBytes({...pkg,scripts:{},private:true}),files);
  await write(output,'tools/AgentHarness/pnpm-lock.yaml',sourceLockBytes,files);
  const packageReports=[];
  for(const item of closure.packages){
    const paths=(await walk(item.directory)).filter(path=>dependencyFile(item.name,path));
    if(!paths.includes('package.json'))fail('dependency_manifest_missing');
    let suppliedLicense=null,licenseFrom=null;
    if(!paths.some(path=>/(?:^|\/)(?:LICENSE|LICENCE|COPYING|NOTICE)(?:[._-].*)?$/i.test(path))){
      if(item.name!=='@koromix/koffi-win32-x64'||item.version!=='3.1.1'||item.pkg.license!=='MIT')fail('dependency_license_missing_'+item.name.replace(/[^a-z0-9]/gi,'_'));
      const parent=closure.packages.find(pkg=>pkg.name==='koffi'&&pkg.version==='3.1.1');if(!parent)fail('prebuilt_license_parent_missing');
      suppliedLicense=await bytes(join(parent.directory,'LICENSE.txt'));licenseFrom='koffi@3.1.1/LICENSE.txt';
    }
    const clean={...item.pkg};if(item.installHooks.length)delete clean.scripts;
    const publishedPackageBytes=item.installHooks.length?jsonBytes(clean):item.packageBytes;
    for(const path of paths){const content=path==='package.json'?publishedPackageBytes:await bytes(join(item.directory,path));
      await write(output,'tools/AgentHarness/node_modules/'+item.name+'/'+path,content,files);
    }
    if(suppliedLicense)await write(output,'tools/AgentHarness/node_modules/'+item.name+'/LICENSE.txt',suppliedLicense,files);
    packageReports.push({name:item.name,version:item.version,lockIntegrity:item.lockIntegrity,
      sourceManifestSha256:sha(item.packageBytes),publishedManifestSha256:sha(publishedPackageBytes),
      removedInstallHooks:item.installHooks,declaredLicense:item.pkg.license??null,licenseFrom,
      licenseFiles:files.filter(file=>file.path.startsWith('tools/AgentHarness/node_modules/'+item.name+'/')&&
        /(?:^|\/)(?:LICENSE|LICENCE|COPYING|NOTICE)(?:[._-].*)?$/i.test(file.path)),fileCount:paths.length+(suppliedLicense?1:0)});
  }
  files.sort((a,b)=>a.path.localeCompare(b.path));
  const manifest={schema:RUNTIME_SCHEMA,version,platform:'win32',architecture:'x64',nodeEngine:pkg.engines.node,
    nodeBundled:false,dependencyInstallScriptsExecuted:false,fixtureFallback:false,credentialsBundled:false,
    externalTelemetry:false,shellPlugin:false,sourcePackageSha256:sha(sourcePkgBytes),sourceLockSha256:sha(sourceLockBytes),
    sharedModules:shared.origin,
    publisherSharedModules:{schema:'ai.native.agent_publisher_shared_modules.v1',originKind:'publisher_snapshot',
      files:files.filter(file=>PUBLISHER_SHARED_SOURCE_FILES.includes(file.path.slice('tools/'.length)))},
    sourceFiles:sources.sort(),packages:packageReports,skippedPlatformPackages:closure.skipped,
    fileCount:files.length,totalBytes:files.reduce((total,item)=>total+item.bytes,0),files};
  await writeFile(join(output,MANIFEST_NAME),jsonBytes(manifest),{flag:'wx'});
  return verifyRuntimeComponent({root:output});
}

export async function verifyRuntimeComponent({root}={}){
  const runtime=assertSupportedRuntime();
  if(!isAbsolute(root??''))fail('root_absolute_required');const directory=resolve(root);
  const manifestBytes=await bytes(join(directory,MANIFEST_NAME),2_000_000),manifest=JSON.parse(manifestBytes);
  if(manifest.schema!==RUNTIME_SCHEMA||!VERSION.test(manifest.version??'')||manifest.platform!=='win32'||
    manifest.architecture!=='x64'||manifest.nodeEngine!=='^22.19.0 || >=24.0.0'||manifest.nodeBundled!==false||
    manifest.dependencyInstallScriptsExecuted!==false||manifest.fixtureFallback!==false||manifest.credentialsBundled!==false||
    manifest.externalTelemetry!==false||manifest.shellPlugin!==false||!SHA.test(manifest.sourceLockSha256??'')||
    !SHA.test(manifest.sourcePackageSha256??'')||!Array.isArray(manifest.files)||manifest.files.length>MAX_FILES||
    !Array.isArray(manifest.sourceFiles)||!Array.isArray(manifest.packages))fail('manifest_invalid');
  const expected=new Set([MANIFEST_NAME]),duplicates=new Set();let total=0;
  for(const item of manifest.files){
    safeRelative(item.path);const normalized=item.path.toLowerCase();
    if(duplicates.has(normalized)||item.path===MANIFEST_NAME||!SHA.test(item.sha256??'')||!Number.isSafeInteger(item.bytes)||item.bytes<0||item.bytes>MAX_FILE)fail('manifest_file_invalid');
    duplicates.add(normalized);expected.add(item.path);const content=await bytes(join(directory,item.path));
    if(content.length!==item.bytes||sha(content)!==item.sha256)fail('file_hash_mismatch_'+item.path);total+=content.length;
  }
  const actual=await walk(directory);if(actual.length!==expected.size||actual.some(path=>!expected.has(path)))fail('file_set_mismatch');
  if(total!==manifest.totalBytes||manifest.fileCount!==manifest.files.length||total>MAX_TOTAL)fail('manifest_budget_mismatch');
  const rootPkg=JSON.parse(await bytes(join(directory,'tools/AgentHarness/package.json')));
  const lockBytes=await bytes(join(directory,'tools/AgentHarness/pnpm-lock.yaml'),2_000_000);
  if(sha(lockBytes)!==manifest.sourceLockSha256)fail('lock_hash_mismatch');const lock=parsePinnedLock(lockBytes.toString('utf8'));assertRootPackage(rootPkg,lock);
  assertExampleProfile(await bytes(join(directory,'tools/AgentHarness/config/profiles.example.json')));
  const allowedSources=new Set(SOURCE_FILES.map(path=>'tools/'+path));
  if(SOURCE_FILES.some(path=>!manifest.sourceFiles.includes('tools/'+path))||manifest.sourceFiles.some(path=>!allowedSources.has(path))||
    new Set(manifest.sourceFiles).size!==manifest.sourceFiles.length)fail('source_allowlist_mismatch');
  const shared=manifest.sharedModules,sharedFiles=new Set(SHARED_SOURCE_FILES.map(path=>'tools/'+path));
  if(!shared||shared.schema!=='ai.native.agent_shared_modules.v1'||shared.originKind!=='frozen_sdk_tools'||
    shared.packageId!=='ai-native-foundation'||!VERSION.test(shared.version??'')||!SHA.test(shared.packageContentSha256??'')||
    !SHA.test(shared.packageManifestSha256??'')||!Array.isArray(shared.files)||shared.files.length!==sharedFiles.size||
    Object.keys(shared).sort().join(',')!=='files,originKind,packageContentSha256,packageId,packageManifestSha256,schema,version')fail('shared_modules_origin_invalid');
  const recordedShared=new Set();
  for(const item of shared.files){
    if(!sharedFiles.has(item.path)||recordedShared.has(item.path)||!manifest.files.some(file=>
      file.path===item.path&&file.bytes===item.bytes&&file.sha256===item.sha256))fail('shared_module_binding_mismatch');recordedShared.add(item.path);
  }
  validatePublisherSharedModules(manifest);
  const packageNames=new Set();
  const expectedPackages=expectedDependencies(lock);
  for(const item of manifest.packages){
    if(packageNames.has(item.name)||!lock.packages[packageKey(item.name,item.version)]||
      lock.packages[packageKey(item.name,item.version)].integrity!==item.lockIntegrity||!SHA.test(item.sourceManifestSha256??'')||
      !SHA.test(item.publishedManifestSha256??'')||!Array.isArray(item.removedInstallHooks)||expectedPackages.get(item.name)!==item.version||
      !Array.isArray(item.licenseFiles)||!item.licenseFiles.length)fail('package_record_invalid');packageNames.add(item.name);
    const pkgBytes=await bytes(join(directory,'tools/AgentHarness/node_modules',item.name,'package.json')),pkg=JSON.parse(pkgBytes);
    if(pkg.name!==item.name||pkg.version!==item.version||sha(pkgBytes)!==item.publishedManifestSha256||!platformMatches(pkg)||HOOKS.some(hook=>pkg.scripts?.[hook]))fail('published_package_invalid');
    if(item.removedInstallHooks.length&&!(item.name==='koffi'&&item.version==='3.1.1'&&item.removedInstallHooks.join(',')==='install'))fail('hook_exception_invalid');
    if(pkg.license!==item.declaredLicense||item.licenseFiles.some(license=>!manifest.files.some(file=>
      file.path===license.path&&file.bytes===license.bytes&&file.sha256===license.sha256)))fail('license_record_mismatch');
    const prefix='tools/AgentHarness/node_modules/'+item.name+'/';
    const packageFiles=manifest.files.filter(file=>file.path.startsWith(prefix));
    if(packageFiles.length!==item.fileCount||packageFiles.some(file=>!dependencyFile(item.name,file.path.slice(prefix.length))))fail('dependency_file_allowlist_mismatch');
    if(item.name==='koffi'&&[...KOFFI_FILES].some(path=>!packageFiles.some(file=>file.path===prefix+path)))fail('koffi_runtime_file_missing');
    if(item.licenseFrom!==null&&!(item.name==='@koromix/koffi-win32-x64'&&item.version==='3.1.1'&&item.licenseFrom==='koffi@3.1.1/LICENSE.txt'))fail('license_source_invalid');
  }
  if(packageNames.size!==expectedPackages.size||[...expectedPackages.keys()].some(name=>!packageNames.has(name)))fail('dependency_closure_incomplete');
  for(const name of Object.keys(ROOT_DEPENDENCIES))if(!packageNames.has(name))fail('root_dependency_missing');
  if(!packageNames.has('@koromix/koffi-win32-x64'))fail('windows_prebuilt_dependency_required');
  const extras=new Set(['tools/AgentHarness/package.json','tools/AgentHarness/pnpm-lock.yaml']);
  for(const file of manifest.files)if(!manifest.sourceFiles.includes(file.path)&&!extras.has(file.path)&&
    ![...packageNames].some(name=>file.path.startsWith('tools/AgentHarness/node_modules/'+name+'/')))fail('unowned_payload_file');
  // Import only the two ordinary entry modules after complete byte validation.
  // Neither creates a provider, reads user credentials/config, nor starts jobs.
  await import(pathToFileURL(join(directory,'tools/AgentHarness/lib/bootstrap.mjs')).href);
  await import(pathToFileURL(join(directory,'tools/AgentHarness/plugins/map-conversation.mjs')).href);
  // Windows persistence lazily loads this prebuilt FFI dependency. Importing
  // bootstrap alone never exercises it and previously hid a packaging defect.
  // This read-only native loader probe does not create a game/provider/session.
  const {default:koffi}=await import(pathToFileURL(join(directory,'tools/AgentHarness/node_modules/koffi/index.js')).href);
  if(koffi.version!=='3.1.1')fail('koffi_loaded_version_mismatch');
  const kernel=koffi.load('kernel32.dll');
  try{
    const currentProcessId=kernel.func('__stdcall','GetCurrentProcessId','uint',[]);
    if(currentProcessId()!==process.pid)fail('windows_ffi_probe_mismatch');
  }finally{kernel.unload();}
  await import(pathToFileURL(join(directory,'tools/AgentHarness/node_modules/@deepseek-ai/dsh-session-persistence-jsonl/lib/index.js')).href);
  return {schema:'ai.native.agent_runtime_verification.v1',status:'verified',version:manifest.version,root:directory,
    manifestSha256:sha(manifestBytes),fileCount:manifest.fileCount,totalBytes:manifest.totalBytes,dependencyCount:manifest.packages.length,
    platform:manifest.platform,architecture:manifest.architecture,nodeEngine:manifest.nodeEngine,nodeBundled:false,
    nodeVersion:runtime.nodeVersion,upstreamModulesImported:true,koffiPrebuiltLoaded:true,windowsFfiLoaderVerified:true,jsonlModuleImported:true,
    sharedModulesVerified:true,sharedSdkVersion:shared.version,
    publisherSharedModulesVerified:true,publisherSharedModuleCount:PUBLISHER_SHARED_SOURCE_FILES.length,
    apiCalled:false,nativeStarted:false,fixtureFallback:false,credentialsBundled:false};
}

// Pure byte-binding check, also used by release regression fixtures without
// constructing a package, loading FFI, creating a provider, or reading config.
export function validatePublisherSharedModules(manifest){
  const record=manifest?.publisherSharedModules;
  const expected=new Set(PUBLISHER_SHARED_SOURCE_FILES.map(path=>'tools/'+path));
  if(!record||record.schema!=='ai.native.agent_publisher_shared_modules.v1'||record.originKind!=='publisher_snapshot'||
    Object.keys(record).sort().join(',')!=='files,originKind,schema'||!Array.isArray(record.files)||
    record.files.length!==expected.size||!Array.isArray(manifest.files))fail('publisher_shared_modules_origin_invalid');
  const seen=new Set();
  for(const item of record.files){
    if(!item||Object.keys(item).sort().join(',')!=='bytes,path,sha256'||!expected.has(item.path)||seen.has(item.path)||
      !SHA.test(item.sha256??'')||!Number.isSafeInteger(item.bytes)||item.bytes<0||!manifest.files.some(file=>
      file.path===item.path&&file.bytes===item.bytes&&file.sha256===item.sha256))fail('publisher_shared_module_binding_mismatch');
    seen.add(item.path);
  }
  return {status:'verified',moduleCount:expected.size};
}
