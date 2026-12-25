// Installation-owned Editor Session capability, not map-generation semantics.
// The private client owns native binding/revision/path and observation handles.
import {isEditorPropertyClient,isEditorPropertyFixtureClient,editorSurfaceTypes} from '../lib/editor-property-client.mjs';

const plugins=new WeakSet();
const empty={type:'object',properties:{},additionalProperties:false};
const parameters={type:'object',properties:{
  targetRef:{type:'string',pattern:'^[a-f0-9]{32}$'},
  colorLinear:{type:'array',items:{type:'number',minimum:0,maximum:1},minItems:3,maxItems:3},
  radiusMeters:{type:'number',minimum:0.1,maximum:64},
  intensityRelative:{type:'number',minimum:0,maximum:10000},
  enabled:{type:'boolean'},castShadows:{type:'boolean'},
},required:['targetRef'],additionalProperties:false};
const materialParameters={type:'object',properties:{
  targetRef:{type:'string',pattern:'^[a-f0-9]{32}$'},
  expectedSurfaceType:{type:'string',enum:editorSurfaceTypes.filter(value=>value!=='unknown')},
  baseColorLinear:{type:'array',items:{type:'number',minimum:0,maximum:1},minItems:3,maxItems:3},
  roughness:{type:'number',minimum:0,maximum:1},metallic:{type:'number',minimum:0,maximum:1},
},required:['targetRef','expectedSurfaceType'],additionalProperties:false};
export const isEditorPropertyPlugin=value=>plugins.has(value);

export function createEditorPropertyPlugin({client}={}){
  if(!isEditorPropertyClient(client))throw Error('editor_property_trusted_client_required');
  return assemble(client,false);
}
// Explicit offline harness fixture only; never chosen by bootstrap/installation
// fallback. Its client and every receipt identify offline_fixture, not Runtime.
export function createEditorPropertyFixturePlugin({client}={}){
  if(!isEditorPropertyFixtureClient(client))throw Error('editor_property_fixture_client_required');
  return assemble(client,true);
}
function assemble(client,fixtureOnly){
  // This flag comes only from the branded, frozen client and its certified
  // installation-owned task service. Neither tool arguments nor config opt in.
  const supportsEditorMaterials=client.supportsEditorMaterials===true;
  const supportsEditorSurfaceObservations=client.supportsEditorSurfaceObservations===true;
  const plugin=Object.freeze({id:'editor-session-property',version:supportsEditorSurfaceObservations||supportsEditorMaterials?'0.4.0':'0.1.0',projectRoot:client.projectRoot,
    deploymentBinding:client.deploymentBinding,supportsEditorProperties:true,
    supportsEditorMaterials,supportsEditorSurfaceObservations,
    ...(fixtureOnly?{fixtureOnly:true}:{}),
    tools:Object.freeze([
      Object.freeze({name:'editor_list_point_lights',executionKind:'native_editor_property',
        description:'读取当前所属可见 Editor Session 的真实点光源。只返回本次观察的短期 targetRef；不是像素照明验收。没有所属 Host、公共 callback 或追溯能力时明确报错。',
        parameters:empty,execute:(args,context)=>client.list(args,context)}),
      Object.freeze({name:'editor_set_point_light',executionKind:'native_editor_property',
        description:'修改刚读取的所属点光源参数，复用原 Editor 历史与原生追溯。先读取灯；只提供 targetRef 和要修改的参数。人工修改、撤销重做或重建后须重新读取，不能重用旧引用。参数变化不证明照明画质。',
        parameters,execute:(args,context)=>client.set(args,context)}),
      ...(supportsEditorMaterials?[
        Object.freeze({name:'editor_list_materials',executionKind:'native_editor_property',
          description:'读取当前所属可见 Editor Session 可修改的无纹理 Primitive 材质，包含地板、结构墙等不同对象，不能一概当作墙。返回短期 targetRef、真实 surfaceType、traversalRole、renderKind、worldBounds 与材质参数。walkable_support 是地板支撑，不是墙面；房间用途或名称不是表面类别。若要求的 architectural_finish 不可编辑，须如实说明，不可用地板或底墙替代。不是像素或派生照明验收。',
          parameters:empty,execute:(args,context)=>client.listMaterials(args,context)}),
        Object.freeze({name:'editor_set_material',executionKind:'native_editor_property',
          description:'修改刚读取且符合用户目标的 Primitive 材质。必须提供 targetRef、expectedSurfaceType 和线性 RGB、粗糙度或金属度；工具在写前核对声明类别与真实对象，unknown 不可写。材质可编辑不代表它是用户要改的墙面；不可用地板或结构底墙替代不支持的主题饰面。不接受纹理、透明度、路径或 Transform。每次修改都会使所有旧引用失效，下一次修改前须重新 list；撤销重做、人工编辑或重建后也须重读。原生参数回读不证明像素或派生照明效果。',
          parameters:materialParameters,execute:(args,context)=>client.setMaterial(args,context)}),
      ]:[]),
      ...(supportsEditorSurfaceObservations?[
        Object.freeze({name:'editor_observe_surfaces',executionKind:'native_editor_property',
          description:'只读观察当前所属可见 Editor Session 的真实 surfaceType、traversalRole、渲染类型、世界 AABB 与原生解析的施工意图。walkable_support 是地板支撑；semanticRole 的房间用途不等于墙。architectural_finish 与 structural_wall 是不同表面，不可互相替代。AABB 仅为几何边界，可见性与像素归属始终 unknown。材质资格不是写授权：本工具不生成 targetRef，写材质仍须 editor_list_materials。最多64件，缺少实际渲染边界时明确 unavailable，不以代理或计划尺寸补算。',
          parameters:empty,execute:(args,context)=>client.observeSurfaces(args,context)}),
      ]:[]),
    ]),
    cancelSession:sessionId=>client.cancelSession(sessionId),
    closeSession:sessionId=>client.closeSession(sessionId),
    close:()=>client.close(),
  });
  plugins.add(plugin);return plugin;
}
