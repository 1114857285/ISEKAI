# 旧遗迹近景候选：铜脉守印基座 R2

**未绑定的原创资产。** 只针对普通玩家在封印箱前最先看到的基座视觉。本来是一个 `4.00 × 1.00 × 3.20 m` 方盒，新件保留同样外包络和连续顶面，加入斜切石边、多层侧面、真实内缩槽和嵌铜守印纹。配色为暖灰玄武石、槽内蓝灰暗石、氧化铜，靠几何与材质分层，不用纯色、现成场景或加全局灯。最亮的交互线索仍应是原箱本身。不是新的箱盖、机关、碰撞或同世界地牢。

[正式候选 GLB](sanctum-seal-dais-r2.glb) 和[导出源](../../../../Tools/OldRuinsArt/Export-SanctumSealDais.mjs) 为完整建模、UV、嵌入式贴图和 GLB 编码，无外部素材、模型服务或依赖。索引分别按三类材质写入，每类有 POSITION / NORMAL / TEXCOORD_0 / TANGENT 与基色、独立粗糙度/金属度贴图；没有法线贴图、自发光、透明、外部资源引用或新增骨骼。按照 [Khronos glTF 2.0 材质标准](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#pbr-materials)（2026-11-22 查询）存放 sRGB 基色，MR 用线性 G 通道粗糙度、B 通道金属度。原作的绕印折线不是可按的 UI 元素，不需要新增提示。

## 放置与保护范围

坐标单位 1 m，glTF Y 向上。几何底中心为局部原点；顶面局部 Y=1.00。普通玩家从负 Z 朝 +Z 接近，因此装饰面在资产 −Z。若正式静态导入会转换左右手坐标，以同一箱位实机看纹样必须朝来路决定是否调 Yaw，禁止同时改关卡坐标。旧域绑定建议为 `IsekaiSandboxScale::OldRuinsMeters(0.00, 0.18, 59.60)`，不缩放；有意只替换 `Isekai.OldRuins.Asset.Sanctum.RelicDais` 的视觉，引擎仍保留原 `4.00 × 1.00 × 3.20`、中心局部 `(0.00, 0.68, 59.60)` 的 Wall 条件碰撞代理。原箱位置 `(0.00, 1.18, 59.60)` 保持不动且位于连续平顶内部。来源为 [正式场景配置](../../../../GameplaySceneProfileConfig.cpp) 的 `Sanctum.RelicDais` / `chestOrigin`。基座底面和窗边外壳不改，几何没有超过原盒，角落斜切对可见边缘与原盒的差异保留实测，不能由 AABB 当成通过。

原封箱实体、开盖动画及铰链、LockCore、LockGlow、遗物特效、触发距离、南北净空、东回廊门逻辑和本作存档一律原样。这份资源不使用 AI Native 私有编译入口，也不是 A 地牢的 `world.handoff`；A 同世界缺口见 [可复现的现行首错](../../../../Docs/MapBriefs20261122/Dungeon/WorldRepro/README_CN.md)。仅应在雪落实机原型通过其独立评审后考虑普通旧域绑定。

```powershell
node Tools/OldRuinsArt/Export-SanctumSealDais.mjs --check
node Tools/OldRuinsArt/Check-SanctumSealDais.mjs
# 只在还没有生成 GLB 的新副本执行；已存在的导出物不覆盖
node Tools/OldRuinsArt/Export-SanctumSealDais.mjs --export
```

R1 首次导出字节可复现，但安装版 `static_pbr.v1` 对缺少 TANGENT 返回 `accessor_unsupported`，不能作为当前档交付；R2 按每个 UV 图表加入真实切线后，重新独立打开并通过 Foundation 0.10.271 的静态 PBR 检查。R2 为 209,256 B，320 三角、960 索引、3 材质、6 个内嵌 256×128 PNG；10 个各自闭合的固体，全部纹理三角非退化。资产 SHA-256 `869608dfb24e2173083f470f8a10061ad043a47ad21c482caca4f3f931d90259`。基座原地与同世界宿主均未加载该文件；检查不能替代 Isekai 渲染层确认。

终点验收是同一构建普通旧域，从主路玩家普通机位记录门前、箱前 1.5–2 m、靠侧绕回三处。分别核查暗石层次是否和箱子分离、纹样朝向、UV 尺度、材质通道在本作静态 GLB 提交路径是否真实采样、旧箱盖动画及取物是否不受影响、旧碰撞和两侧净空同版未漂移。禁止用这份 GLB 或格式检查宣称上屏/遮挡/角色/配光通过。
