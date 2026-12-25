// Installation-owned plugin boundary. Never load modules named by a model call.
import {isMapProductPlugin} from '../plugins/map-product.mjs';
import {isMapConversationPlugin} from '../plugins/map-conversation.mjs';
import {isEditorPropertyPlugin} from '../plugins/editor-session-property.mjs';
const ID = /^[a-z][a-z0-9-]{0,63}$/;
const TOOL = /^[a-z][a-z0-9_]{0,63}$/;
const MAP_PRODUCT_TOOLS=new Set(['map_prepare_draft','map_draft_status','map_draft_result','map_cancel_draft',
  'map_start_preview','map_preview_status','map_stop_preview','map_open_manual_panel']);
const MAP_CONVERSATION_TOOLS=new Set(['map_list_attachments','map_room_intents','map_propose_room_selections',
  'map_evaluate_room_selections','map_build_attachment','map_task_status','map_task_stop','map_task_preview','map_task_manual']);
const EDITOR_MATERIAL_TOOLS=new Set(['editor_list_materials','editor_set_material']);
const EDITOR_SURFACE_TOOLS=new Set(['editor_observe_surfaces']);
const EDITOR_PROPERTY_TOOLS=new Set(['editor_list_point_lights','editor_set_point_light',...EDITOR_MATERIAL_TOOLS,...EDITOR_SURFACE_TOOLS]);
export function validatePlugins(plugins,{offlineDraftAuthoring=false,nativePreview=false,nativeEditorProperties=false}={}) {
  if(typeof offlineDraftAuthoring!=='boolean')throw Error('plugin_draft_permission_invalid');
  if(typeof nativePreview!=='boolean')throw Error('plugin_native_preview_permission_invalid');
  if(typeof nativeEditorProperties!=='boolean')throw Error('plugin_native_editor_property_permission_invalid');
  if (!Array.isArray(plugins) || plugins.length > 32) throw Error('plugin_list_invalid');
  const ids = new Set(), names = new Set();
  for (const plugin of plugins) {
    if (!plugin || !ID.test(plugin.id) || typeof plugin.version !== 'string' || !plugin.version) throw Error('plugin_identity_invalid');
    if (ids.has(plugin.id)) throw Error('plugin_duplicate:' + plugin.id);
    ids.add(plugin.id);
    const controlled=isMapProductPlugin(plugin)||isMapConversationPlugin(plugin);
    const editorProperty=isEditorPropertyPlugin(plugin);
    if(editorProperty&&!nativeEditorProperties)throw Error('plugin_native_editor_property_not_authorized');
    if(controlled&&!offlineDraftAuthoring)throw Error('plugin_offline_draft_not_authorized');
    if(controlled&&plugin.supportsNativePreview===true&&!nativePreview)throw Error('plugin_native_preview_not_authorized');
    if (!Array.isArray(plugin.tools) || plugin.tools.length > 64) throw Error('plugin_tools_invalid:' + plugin.id);
    if((plugin.id==='map-product'||plugin.tools.some(tool=>MAP_PRODUCT_TOOLS.has(tool.name)))&&!isMapProductPlugin(plugin))throw Error('plugin_map_product_identity_required');
    if((plugin.id==='map-conversation'||plugin.tools.some(tool=>MAP_CONVERSATION_TOOLS.has(tool.name)))&&!isMapConversationPlugin(plugin))throw Error('plugin_map_conversation_identity_required');
    if((plugin.id==='editor-session-property'||plugin.tools.some(tool=>EDITOR_PROPERTY_TOOLS.has(tool.name)))&&!editorProperty)throw Error('plugin_editor_property_identity_required');
    for (const tool of plugin.tools) {
      if(EDITOR_MATERIAL_TOOLS.has(tool.name)&&plugin.supportsEditorMaterials!==true)throw Error('plugin_editor_material_not_installed');
      if(EDITOR_SURFACE_TOOLS.has(tool.name)&&plugin.supportsEditorSurfaceObservations!==true)throw Error('plugin_editor_surface_not_installed');
      if (!TOOL.test(tool.name) || !tool.description || typeof tool.execute !== 'function' || !tool.parameters || typeof tool.parameters !== 'object') throw Error('plugin_tool_invalid:' + plugin.id);
      if (names.has(tool.name)) throw Error('plugin_tool_duplicate:' + tool.name);
      // Native preview is not a generic mutation permission. Only the publisher's
      // branded map plugin, assembled with a trusted controlled-preview adapter,
      // may expose it; model/config fields cannot grant this installation seam.
      const mapProduct=controlled;
      const draft=tool.executionKind==='offline_draft'&&offlineDraftAuthoring&&mapProduct;
      const preview=tool.executionKind==='native_preview'&&nativePreview&&offlineDraftAuthoring&&mapProduct&&plugin.supportsNativePreview===true;
      const property=tool.executionKind==='native_editor_property'&&nativeEditorProperties&&editorProperty&&plugin.supportsEditorProperties===true;
      if (tool.executionKind !== 'offline_read' && !draft && !preview && !property) throw Error('plugin_execution_kind_not_yet_supported:' + tool.name);
      names.add(tool.name);
    }
  }
  return plugins;
}
