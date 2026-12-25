# 双桥集 · 盆地外圈与防越界

镇留在谷底。屋顶以上的轮廓由错落的山脊和成团的混合林形成，低处保留河谷开口；失去可玩的前方由看得见的石／岩堤说明。地形绘制继续到堤后，越界点不是画面尽头。不改摄像机或雾、不加夹住角色坐标的逻辑，也不生成第二张有碰撞的地形。

实景参考：实看 National Trust [Dunster Castle and Watermill](https://www.nationaltrust.org.uk/visit/somerset/dunster-castle-and-watermill) 的 **Dunster Castle from the parkland** 原照（James Aitken，拍摄日期不明，2026-11-23 核阅）。谷边树群有明显高低与色块差，坡顶有开口，远处仍能看出下一层山脊。保留这种分层和留白，不复制城堡、树木照片或尺寸。另核 [Exmoor 国家公园 Dunster 保护区正式报告](https://www.exmoor-nationalpark.gov.uk/__data/assets/pdf_file/0017/5930/ExmoorNat_Dunster-060219.pdf) 第 4–5 页的谷口、沿溪小路与不同丘陵；图目文字可查，PDF 抓图超时，不将其当第二张已经看过的实拍。所有游戏尺寸来自已经签字的本作 [镇图](../../../../Docs/MapBriefs20261122/GreenfallMarketTown/town-design.v1.json) 和物理承托数据，不是实景的比例复刻。

比较过两个边界方案。A 在旧近处平板边直接加围墙，快，但会封住签字的北岸/东坡并把墙紧贴建筑。B 把物理可玩范围与更远景深分开，将镇、老湖和服务门全保留在连续承托内，再由外围岩堤拦截，树和山延续在堤后。本件采用 B，外部只是主题一致的远景，并不伪装成开放玩法区域。布置见[等比结构图](landscape-plan.svg)。

- 载入父项目统一地形 `TownGround/greenfall-double-bridge-town.dxterrain`，仅匹配 SHA `55b8e1ba2cb94aefed5c992fb3de8b91bf4bc37ef3cc973e6bbb0f0379b50655`；外圈不复制碰撞。SDK 源、旧湖和地块均不由本件写入。可视近接边准确复用 257×257 / 1.125 m 源的 1,024 个外沿节点，沿相同 XZ 格边把脊谷送往更远处。
- [greenfall-rim.glb](greenfall-rim.glb) 1,173,940 bytes、17,556 三角、5 段、65 树、两张本作生成的 sRGB 贴图；世界 `[493.5,0,7.5]`，转角 0、缩放 1。负载不靠 ECS 每棵提交。当前未做帧时或实机材质拼边验收；只有离线位置相接，不把它说成无可见拼缝。
- 114 个墙体和其可见基座使用同一轴向盒；默认 Kinematic fallback 用真实 AABB 扫掠，不会出现来源斜长盒对角处多出看不见的三角挡区。最低段在踏面以上 3.75 m；23 边的逐边区间并连续覆盖，另取 4,190 个间距 ≤0.20 m 的覆盖样本。保护扩展矩形最少留 2.96 m，老钓鱼区域最少留 1.87 m；签字道路保护线离堤至少 42.245 m，最近的签字建筑地块角点约 22.52 m。首轮斜盒按默认物理推演时，老湖发生阻挡并且新镇边距仅 0.675 m，保存了失败数值，再订接缝组合，现不降原阈值。跳跃等极值、真人是否看懂边界仍要现场测。

作者脚本为 [Build-GreenfallLandscape.mjs](../../../../Tools/SettlementDesign/Build-GreenfallLandscape.mjs)，在仓库根用 `node Tools/SettlementDesign/Build-GreenfallLandscape.mjs` 从落盘二进制复算。已有文件只能用 `--update <现有候选 SHA>` 显式重建。接线使用 [GreenfallLandscape.h](../../../../GreenfallLandscape.h)：真实地形与 GLB 钉住同批字节，准备模型边界及渲染后，才在当前确为绿落且未出场时通过 `SubmitWallBodies` 随同原生支持提交；按 `OwnsWall` 记录真实碰撞证据。退出后没有新的 wall touch；战役地图和其他节点不挂此资产。完整数值见 [manifest](landscape.manifest.json)。

正式复核（目前未执行）：从普通绿落入口走到南门内、市集、行会外、桥头及钓鱼岸，5 处每处固定正常跟随相机方向 3 个，保存当前正式图同版交独立评审；从正常机位另测仰望坡肩与合法俯看，不用上帝视角充数。检查坡面边缘、材质缝、锯齿／平板断口、林线景深和帧时；沿东西南北各边及两个斜向接缝连续走、冲刺、跳，读取具名墙 hit、脚底支撑和真实退回。最后走南门出镇、同旗重进、历史码头借竿，再核没有误挡出入。按发布端边界标准判断，离线通过不替代实际边缘不可见率、碰撞和《双桥集》整图完成。
