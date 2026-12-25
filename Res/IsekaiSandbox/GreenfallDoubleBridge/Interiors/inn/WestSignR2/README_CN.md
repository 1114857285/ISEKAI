# 河畔旅店西门小挂件（离线候选）

NorthValleyLive15 普通来向 f6863 无旅店标识；R4 普通来向 f6519 的立柱招牌可以认出旅店，但在近距离挡住远端地标和右侧街面。R4 返程 f8161 招牌只切入右侧，证明此问题集中在特定来向。此候选取代现役立牌，门槛、地面铺装、外墙、服务、灯、角色及默认镜头不变。

- 用 `wall-tankard.check.json` 的 `asset`、`instance` 替换 **`inn-west-tankard-r1`**，不要与旧立柱同时出现。`inn-west-apron-r1` 保留。不需要新碰撞或业务绑定。
- GLB 已按实米导出，挂件牌心 `(517.37, 3.47, 0.97)`，yaw 为 0（斜向已经烘焙在网格），牌宽 0.52 m、高 0.32 m。老立牌的青绿牌底和双面啤酒杯浮雕直接读取并按比例复用，原材质数值不变；贴真墙的新方铁底、短木臂及两根悬带替代落地立柱。
- 世界位于 `[517.111, 3.310, 0.614]..[517.937, 3.797, 1.136]`。最外伸约 0.789 m，最低点仍在门顶上方 0.190 m、最南点仍在门洞北缘以北 0.314 m。对现役 `inn-batch-architecture` 西立面原生导出网格与 `inn-vertical-part-24` 共同核对，九个安装点均在 x=517.9 m；不把孤立的碰撞盒当成能看见的墙。

复做（从仓库根执行，使用仍挂旧立牌的 R4 原绑定）：

```powershell
node Res/IsekaiSandbox/GreenfallDoubleBridge/Interiors/inn/WestSignR2/Build-InnWestSignR2.mjs --build
node Res/IsekaiSandbox/GreenfallDoubleBridge/Interiors/inn/WestSignR2/Build-InnWestSignR2.mjs
```

`--build` 拒绝覆盖；不加参数，仅重算并与已保存的 GLB 和证明 JSON 比对。当前只通过离线尺寸、几何、材料与墙面接触检查；未运行游戏。可见复测：保留西侧 `(509.4,-4) → (513.5,-1) → (516.2,-1)` 再转进门，记录三处普通能否分别认出杯标与门；同时对比 f6519 来向与 f8161 回看，确认正向路线和远端门地标不再被新牌遮住。未获得同姿态/同镜头证据之前，不称正式相机通过。
