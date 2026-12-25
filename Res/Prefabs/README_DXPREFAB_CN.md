# DX12 Prefab 文件格式 v1

本目录保存运行时编辑器的第一版 Prefab 文件化契约。当前编辑器仍优先使用代码里的模板注册表；这些 `.dxprefab` 文件用于固定字段、命名和默认值，下一阶段可以直接把模板注册表替换成磁盘加载。

## 边界

- Prefab 表示“一个可生成 actor 的默认配置”，不是关卡实例。
- 关卡实例保存在 `Res/Levels/*.dxlevel`，包含位置、旋转、缩放、层级关系、可见性和锁定状态。
- Prefab v1 暂不表达子节点层级；复杂 Prefab 后续用 `children` 块扩展。
- Add Actor 面板会扫描 `Res/Prefabs/*.dxprefab`。同 `prefabId` 的磁盘文件优先于内置代码模板；面板里的 `*` 表示该模板来自磁盘文件。
- 文本格式保持易读、可 diff、可手工修复。

## 字段

- `prefabId`：稳定 ID，例如 `primitive.cube`、`gameplay.door`。
- `actorType`：对应 `DebugEditorActorType` 枚举整数。
- `kind`：对应 `PrimitiveMeshKind` 枚举整数。
- `scale/color`：默认可视尺寸和颜色。
- `collider/role/material/trigger/dynamic`：默认物理 authoring。
- `openOffset/destination/pingPongAxis/pingPong`：玩法组件默认参数。

## 经验规则

- 新增编辑器模板时，同步增加一个 `.dxprefab` 样例或更新本说明；运行时可点 `Reload Prefabs` 重新扫描。
- 运行时加载 Prefab 时仍要经过同一套 `DebugEditorPrimitiveCreateRequest`，避免磁盘格式绕过 ECS/Physics authoring 规则。
- `Save Prefab` 会从当前主选中对象生成 `user.<name>_<entity>.dxprefab`。这是快速复用灰盒/装饰/机关配置的单 actor 模板，不是完整嵌套 prefab 系统。
- v1.1 字段可包含 `roughness`、`metallic`、`colliderShape`；旧文件没有这些字段时继续使用默认 PBR 值和默认碰撞代理形状。

## Model Prop 说明

- 普通模型文件不一定需要写 `.dxprefab`：Add Actor 的 `Models` 页会直接扫描 `Res/Model/Gltf/*.glb`、`Res/Model/Gltf/*.gltf` 和 `Res/Model/Gltf/*.obj`。
- 如果要用 `.dxprefab` 包一层默认配置，可以写 `actorType 10` 并增加 `modelPath Res/Model/Gltf/YourModel.glb` 或 `modelPath Res/Model/Gltf/YourModel.obj`。创建后 Scene 会按 `modelPath` 查找已加载的模型 asset。
- 同一个 `modelPath` 放置多次会共享同一份模型资源；glTF/glb 共享 glTF mesh/material/texture/runtime renderer，OBJ 共享一份已上传静态 mesh。`.dxlevel` 只保存路径和 authoring 数据，不保存 GPU/Jolt runtime 句柄。
- OBJ 第一版适合静态装饰，读取几何和 `.mtl` 第一份 `Kd` 基础色；复杂多材质/贴图后续由 Asset Importer 阶段处理。
- Prefab 只保存默认值，实例改动写入 `.dxlevel`。
