# 双桥集北河口 · 岩岸与排水涵候选

木桥西岸的 [Live03 原帧 7410](../../../../Docs/IsekaiSandbox/Evidence/GreenfallWholeTown20261123/Live03/manual-032720458.png) 中，河水撞向一整面水平灰墙，周围轮廓按矩形盒跳高。水面资产实际越过该面：北段水面 Y=`−0.10`，取原地形和 GLB，现有围堤正面为 Z=`−120.1814`，河面从城镇侧延伸到这条面外至少 1m。因此主因不是水段欠长，而是 `PhysicalStoneAndRockRim` 把北岸的关闭边界表现成没有出水结构的墙。墙后水深景由现有 terrain 保留；现阶段不把截图当成精确渲染对象 ID 或干预结果。

本案保留围堤的可读阻挡职能，但沿水口 9 段把正面从灰砌块换为较低反差的页岩、侵蚀带和苔色，顶部为同墙底面范围内的低岩冠。中心接三个低矮带格栅的水涵口；实际生成每口 7 根栅条、0.158m 净间距，水上最高 1.28m，凹深仅 0.10m 且背面封实。不是可穿过的洞、假门或新路线。保留现有水网格、水高、地形、所有 114 个真实边界碰撞体及原坐标，不加障碍/雾/裁切或假装把镇域做大。

2026-11-23 设计参考：[Historic England 水磨地景报告](https://historicengland.org.uk/research/results/reports/7544/HistoricWatermillLandscapesANationalOverview) 第 17 图（Horstead 的涵口、水与建筑体的从属关系），以及 [Historic England/Dunster 磨坊水路登记](https://historicengland.org.uk/listing/heritage-gateway/results/record/f51f9867-9a4c-42dd-b297-08bba1412071/MEM24623) 对过路涵洞和水闸运行关系的说明。借用低出水口归附一道真实边界的做法，不照搬建筑或资产，也没有模拟水量。

实施只允许另在获批构建中替换 [manifest](north-outfall-revision.manifest.json) 的 `replacementVisualOnly`；它提供完整 GLB、旧定位 `[493.5,0,7.5]`、旧模型包围盒、SHA。生成器没有写现役 `GreenfallLandscapeData.inl` 或 Landscape 旧 GLB。不能与原 asset 同时叠画。另开项目进程或重建前，请先保存现有结果；不应热替换当前进程绑定的文件。回退只恢复原视觉 pin，物理数据一直相同。复核命令 `node Tools/SettlementDesign/Build-GreenfallNorthOutfallRevision.mjs`，也会检验保护源 SHA；首次 `--build`，应产生新候选而不是覆盖旧件。

- 原远景、树和其余北/其他方向墙片保留原始二进制；仅从原 rim 索引去掉 36 片（9 盒的朝镇正面与顶部），添加 668 片，模型共 18,188 三角。原 7MB 资产限制下成品 1,311,644 bytes。初版试算因新增 1,088 片超过候选 720 片预算被拒，本版减少岩面横切与拱细分，未放宽预算。
- 所有新顶点均在对应原墙物理 XZ 范围内，壳顶部最高高出原碰撞 0.544m（原有岩帽加本轮起伏，不新增承托）。北河口每口 9 个纵向切片、每片 3 个跨墙样点均命中原水网格，且地面在水下至少 0.10m；不是对此处角色运动碰撞的验证。
- **复拍**：同会话原帧实际玩家位 `(442.086,0.783036,−58.7433)`，角色静止在木桥西岸，取画面中原断面中央，向北偏东约 7–8°，等距/俯仰/肩位及日照；原启动跟随值 6.4m、1.05m，不冒充已绑定的相机矩阵。先保存完整 `scene_color` 做这处观察，再回 `player_presentation` 核对不会把水涵读成通路。另外从木桥桥面中部朝同一河口观察，以发现近岸末端遗留灰墙、无支撑岩冠或水面被误盖。必须用正常玩家输入，不开自由相机；本轮只有离线复核，没有新实机或新穿越证据。
