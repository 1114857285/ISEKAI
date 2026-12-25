# Physics：自研 DX12 物理核心

<!-- AI_NAV_PHYSICS_CORE -->

路线见 [自研物理技术路线](../Docs/IsekaiSandbox/CrownCity/PHYSICS_DIRECTION_CN.md)。本目录是新物理系统的代码根。

## 给验收者的书签

所有入口都打了 `AI_NAV_PHYSICS_*` 标签，可以用 `Tools/AgentPeek.ps1` 或直接搜索标签跳转。

| 标签 | 文件 | 内容 |
| --- | --- | --- |
| `AI_NAV_PHYSICS_CORE` | 本文件 | 总入口 |
| `AI_NAV_PHYSICS_UNITS` | `PhysicsUnits.h` | 单位约定和与旧 Fracture 世界（吨、千牛）的换算 |
| `AI_NAV_PHYSICS_MATERIALS` | `PhysicsMaterials.h` | 材料库，所有层共用 |
| `AI_NAV_PHYSICS_FORMULAS` | `PhysicsFormulas.h` | 高性能算式库：岩体强度、块度分布、崩塌距离、溃坝、水压、梁弯曲 |
| `AI_NAV_PHYSICS_LEDGER` | `PhysicsLedger.h` | 实体积守恒账本 |
| `AI_NAV_PHYSICS_PROFILE` | `PhysicsProfile.h` | 按地图选的两套物理配置 |
| `AI_NAV_PHYSICS_BENCHMARKS` | `PhysicsBenchmarks.h` | 基准场景、参考值、理性和感性两种验收 |
| `AI_NAV_PHYSICS_EXTEND` | 各文件 | 预留的扩展点 |
| `AI_NAV_PHYSICS_AI` | `../Tools/PhysicsAI/`、`../Res/physics_gns.hlsl` | AI 训练与 HLSL 推理管线 |

## 设计约束

1. **够快优先。** 公式库全部是内联、无分配、无虚函数的纯函数，同一份公式以后会镜像到 HLSL。
2. **灵活但不损失性能。** 扩展靠数据（材料表、配置档、基准表）和编译期常量，不靠运行时多态。新增材料、新档位、新基准只加表项。
3. **一份材料，一本账。** 所有层读同一张材料表，所有层之间的转移都过账本，实体积守恒可以随时核对。
4. **头文件不依赖渲染器。** 物理核心可以在无窗口的测试程序里单独运行和计时。

## 测试

- `Tools/TestPhysicsCore.ps1`：公式、账本、材料表、基准表的单元测试。
- `Tools/RunPhysicsPileBench.ps1`：无窗口的 Jolt 碎块堆基线，同时导出 AI 训练数据。
- `Tools/TestPhysicsGns.ps1`：AI 推理着色器与 Python 参考输出的一致性和耗时。
