import {isMapProductAdapter} from '../lib/map-product-adapter.mjs';
const installed=new WeakSet();
const freeze=value=>{Object.freeze(value);for(const v of Object.values(value))if(v&&typeof v==='object')freeze(v);return value;};
export const isMapProductPlugin=plugin=>installed.has(plugin);

// Constructed only by the trusted application. It cannot be reconstructed by
// JSON, relabelled as read-only, or installed through a model tool call.
export function createMapProductPlugin({adapter}={}) {
  if(!isMapProductAdapter(adapter))throw Error('map_product_trusted_adapter_required');
  const jobSchema={type:'object',properties:{jobId:{type:'string',pattern:'^[a-f0-9]{32}$'}},required:['jobId'],additionalProperties:false};
  const tools=[{
    name:'map_prepare_draft',executionKind:'offline_draft',
    description:'使用共享确定性导入和装修生成器准备草图并登记人工目录。返回异步 job；不是 Runtime、可玩性或最终地图完成。不能提供路径、脚本、命令或最终坐标 Plan。',
    parameters:{type:'object',properties:{document:{type:'object'},targetId:{type:'string',pattern:'^[a-f0-9]{32}$'}},required:['document'],additionalProperties:false},
    execute:(input,execution)=>adapter.start(input,execution),
  },...[
    ['map_draft_status','读取本会话拥有的地图任务进度和真实业务状态；Agent idle 不代表生成完成。','poll','offline_read'],
    ['map_draft_result','读取已收口的草图反馈，仍不代表原生地图验收。','result','offline_read'],
    ['map_cancel_draft','请求协作取消并等待进程和事务回执。已提交不冒称回滚；超时返回 unresolved。','cancel','offline_draft'],
  ].map(([name,description,method,executionKind])=>({name,description,executionKind,parameters:jobSchema,
    execute:(input,execution)=>{execution.signal?.throwIfAborted();return adapter[method](input,execution);}}))];
  if(adapter.supportsNativePreview===true){
    const draftSchema={type:'object',properties:{draftJobId:{type:'string',pattern:'^[a-f0-9]{32}$'}},required:['draftJobId'],additionalProperties:false};
    tools.push(...[
      ['map_start_preview','在独立可见 Construction Host 构造本会话已登记草图。不接收脚本、路径、PID或最终坐标；不是 Actor 测试或地图验收。','startPreview',draftSchema],
      ['map_preview_status','读取所属原生作业的构造、等待、停止和清理状态。ready 只表示构造预览。','previewStatus',jobSchema],
      ['map_stop_preview','协作停止后续派发，等待已派发的有界同步构造结束，再核对原生零残留和拥有的进程退出。不保证批次中途抢占。','stopPreview',jobSchema],
      ['map_open_manual_panel','仅打开并选中本会话地图的人工面板，不自动进入游戏；原生预览必须已清理。','openManualPanel',draftSchema],
    ].map(([name,description,method,parameters])=>({name,description,parameters,executionKind:'native_preview',execute:(input,execution)=>adapter[method](input,execution)})));
  }
  const plugin={id:'map-product',version:adapter.supportsNativePreview?'0.2.0':'0.1.0',deploymentBinding:adapter.deploymentBinding,projectRoot:adapter.projectRoot,
    supportsNativePreview:adapter.supportsNativePreview===true,tools,
    cancelSession:sessionId=>adapter.cancelSession(sessionId),
    closeSession:sessionId=>adapter.closeSession(sessionId),close:()=>adapter.close()};
  freeze(plugin);installed.add(plugin);return plugin;
}
