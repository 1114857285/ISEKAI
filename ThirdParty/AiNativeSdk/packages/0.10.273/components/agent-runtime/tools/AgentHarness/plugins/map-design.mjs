// Offline plugin starter: saved authoring source is not Runtime/playtest proof.
import { parseMapFile } from '../../RoomSketch/files.mjs';
import { documentLevels, isVertical } from '../../RoomSketch/vertical-model.mjs';

const boundary = {
  runtimeVerified: false,
  actorPlaytestAuthorized: false,
  productionSceneModified: false,
};

const parameters = {
  type: 'object',
  properties: {
    document: {
      description: '房间草图或地图 bundle 的 JSON 对象/JSON 字符串；不接受文件路径。',
      oneOf: [
        { type: 'object', additionalProperties: true },
        { type: 'string' },
      ],
    },
  },
  required: ['document'],
  additionalProperties: false,
};

function checkAbort(signal) {
  if (!signal?.aborted) return;
  const error = new Error('地图离线工具已取消。', { cause: signal.reason });
  error.name = 'AbortError';
  throw error;
}

function readDocument(args) {
  if (!args || typeof args !== 'object' || Array.isArray(args)
      || !Object.hasOwn(args, 'document')
      || Object.keys(args).some(key => key !== 'document')) {
    throw new TypeError('地图工具只接受 document 参数；不接受路径或命令。');
  }
  const document = args.document;
  if (typeof document !== 'string'
      && (!document || typeof document !== 'object' || Array.isArray(document))) {
    throw new TypeError('document 必须是地图 JSON 对象或 JSON 字符串。');
  }
  // This is the editor's existing parser, including bundle source selection,
  // version validation, source cloning and the authoring document size limit.
  return parseMapFile(typeof document === 'string' ? document : JSON.stringify(document));
}

function inspectAuthoring(document) {
  const vertical = isVertical(document);
  const levels = documentLevels(document);
  return {
    schema: 'ai.native.agent_map_inspection.v0.1',
    status: 'authoring_inspected',
    counts: {
      rooms: document.rooms.length,
      doors: document.doors.length,
      levels: levels.length,
      verticalConnections: document.verticalConnections?.length ?? 0,
      floorVoids: document.floorVoids?.length ?? 0,
    },
    source: {
      schema: document.schema,
      mapId: document.id,
      title: document.title,
      revision: document.revision,
      units: document.units,
      levelSource: vertical ? 'explicit_author_levels' : 'implicit_single_level',
      rooms: document.rooms,
      doors: document.doors,
      levels,
      ...(vertical ? {
        verticalConnections: document.verticalConnections,
        floorVoids: document.floorVoids,
      } : {}),
      startRoomId: document.startRoomId,
      goalRoomId: document.goalRoomId,
    },
    structureHints: [
      '数量来自共享解析器确认的原作者草图；房间 ID、用途、几何和门连接未重画或改写。',
      vertical ? '楼层来自源图的显式标高与房间楼层绑定。' : '旧版单层草图使用共享模型的隐式地面层；不是新增楼层。',
      '地图 bundle 的缓存 graph/constructionPlan 不作为检查依据；这里只检查源结构，不判断可导入、碰撞或试玩通过。',
    ],
    ...boundary,
  };
}

export function createMapDesignPlugin({ inspector } = {}) {
  if (inspector !== undefined && (inspector === null || typeof inspector.inspect !== 'function')) {
    throw new TypeError('inspector 必须提供共享 inspect(document) 接口。');
  }
  return {
    id: 'map-design',
    version: '0.1.0',
    tools: [
      {
        name: 'map_inspect_document',
        description: '离线读取房间草图/地图 bundle 的原作者结构，返回真实房间、门和楼层数量；不启动 Runtime，不提供碰撞或试玩许可。',
        executionKind: 'offline_read',
        parameters,
        async execute(args, { signal } = {}) {
          checkAbort(signal);
          const document = readDocument(args);
          checkAbort(signal);
          return inspectAuthoring(document);
        },
      },
      {
        name: 'map_check_import',
        description: '通过宿主注入的共享离线导入检查器检查源图；未配置时明确 unavailable。检查不是 Runtime 验证或正式地图修改。',
        executionKind: 'offline_read',
        parameters,
        async execute(args, { signal } = {}) {
          checkAbort(signal);
          const document = readDocument(args);
          checkAbort(signal);
          if (!inspector) {
            return {
              schema: 'ai.native.room_sketch_draw_preflight.v1',
              status: 'unavailable',
              findings: [{
                code: 'map_import_inspector_unavailable',
                kind: 'unknown',
                ids: [],
                text: '宿主未注入共享导入检查器；尚未检查可导入性，不能判定通过。',
              }],
              ...boundary,
            };
          }
          let result;
          try {
            // createImportInspector currently has no AbortSignal interface.
            // Keep awaiting completion: abort does not claim its compiler stopped.
            result = await inspector.inspect(document);
          } finally {
            checkAbort(signal);
          }
          if (!result || typeof result !== 'object' || Array.isArray(result)
              || typeof result.status !== 'string') {
            throw new TypeError('共享导入检查器未返回有效的状态报告。');
          }
          return { ...result, ...boundary };
        },
      },
    ],
  };
}
