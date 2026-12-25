# 双桥集六栋室内：项目 GLB 和宿主绑定

实装候选交接。以下是作者产物及绑定，不授权 Actor，不是整图验收。普通入口是本作有权威的绿落本地场景。玩家应能找到外门、走到实际使用面、完成或取消业务、回街及重进验证。E 标签、装修、静态净空和别版录像都不能替代这些结果。

## 设计问题与实景依据

怎样让房间用途从门口和实际工作位置被玩家看见，而不是搬一个 E 到空房？在同等原门和轮廓内比较两案：让客人穿工作台的开放短路，或先认出服务、再绕开放的走道、保工作侧。采用各作者原案经过体积、视觉和使用关系复核的方案。2026-11-23 JST 核对同地进门、主景与用途：

| 原页及实际视图 | 对本镇的选择 |
| --- | --- |
| [Alexandria 市方药铺馆，第二层 2017 虚拟参观照片](https://www.alexandriava.gov/museums/location/visit-stabler-leadbeater-apothecary-museum) | 木工位与储瓶分边，真实工具在台上。保留前厅和内门，工间把磨钵、坩埚、澄清装置做成三种用途形状，供玩家从走道站侧分别操作；不复制近代药房器皿或照片尺寸。 |
| [Lacock 客栈外景 IOE01/03676/11](https://historicengland.org.uk/images-books/photos/item/IOE01/03676/11) 与[经营方同址生活/室内图](https://www.signoftheangel.co.uk/angel-life) | 可辨认的稍退门和落客过渡。桌组位于主厅走道旁，炉与静谈不塞吧台入口；保现役传闻、旅行者和冒险者。不凭空新增租房收益。 |
| [Historic England 1198376](https://historicengland.org.uk/listing/the-list/list-entry/1198376) 和 [Lacock Tithe Barn 室内照片](https://www.greatbarns.org.uk/lacock_tithe_barn.html) | 大物料可以在入口腾出回转，粮袋、分拣和干交付靠侧。保签字门轴、原救济箱交付动作；不照搬大谷仓的穿车第二门。 |
| [Gregory’s Store 馆方资料](https://bclm.com/wp-content/uploads/2021/08/gregorysgeneralstore-information-1.pdf) 与[同址陈列工作台实拍](https://www.geograph.org.uk/photo/3579623) | 货物贴墙，进门先看货；斜对门的北柜台供实际交易，背后留补货线。室外商人和室内柜台共用同一市场库存，不复制货价。 |
| [Weald & Downland Museum，Southwater Forge 1910 内景](https://www.wealddown.co.uk/buildings/smithy-from-southwater/) | 炉和送风一侧，作业面留安全站位。交收台位于朝街冷区；砧台有独立轮廓。不借厨房或 Ironford 的高阶任务资产充当维修。 |
| [Landmark Trust《Purton Green History Album》p43–46](https://www.landmarktrust.org.uk/globalassets/3.-images-and-documents-to-keep/history-albums/purton-green-history-album.pdf) | 同址旧椽架和炉基贯穿修前修后；给原有 roof/hearth/lock 三个状态分别制作实体增量。门闩只改门框侧，不用常驻板挡回程。 |

## 可重开内容与载入

- [作者定位](service-authoring.v1.json)逐栋指向 RoomSketch、原生结构、签字门位及站位。缺专用室内配方的旧首错 interior_recipe_not_selected 仍留在各栋 README。项目自有美术管线直接绑定原生结构；不重造 SDK 室内求解器或发布功能结论。
- Build-ServiceInteriors.mjs 由原生结构 floor/wall/lintel 生成游戏承托/包墙，只放作者明确列的成品工作物件，对应各 GLB 摘要和相对变换。所有 site_guard 和预览小前坪楼板不装进正式街。这不能替代发布端室内外正式同世界合同。
- 药铺最初正式可见启动在大量独立模型注册期间崩溃，尚不能单凭最后一行日志判定原因；保留原资源供复现。`node Res/IsekaiSandbox/GreenfallDoubleBridge/Interiors/Pack-ApothecaryRenderBatches.mjs apothecary` 和同入口 `inn` 分别输出三批 [药铺](apothecary/binding-batched.v1.json)（30→3）和[客栈](inn/binding-batched.v1.json)（15→3）。每个 `render-batches/editable-source-index.json` 保存原模型、材质、变换与输出三角索引范围；地面独立、无 UV/几何简化，业务与碰撞不改。静态批处理并不能证明启动崩溃消失。
- Author-IndoorFoundationEdits.mjs 输出 [同一 1.125m 地形的 241 个带 baseHeight 的编辑点](foundation-edits.v1.json)。全镇合成必须校原数据、拒绝北岸分支冲突、只写一次。作者 0.10m 投影六栋板下无高于板的旧地形，门横断面约 1.96–4.40cm，沿原道路最大 1.00cm 变化，正式仍要验证实际坡面、支承和走法。不是给旧地形盖一层板了事。
- Review-ServiceInteriorFootprints.mjs 以 0.12m 平面网格和 0.375m 半径预检，药铺四工位、客栈六点、粮仓、杂货一层及半屋炉旁有室内样点。起点已经在门里，不代表过外门、碰撞、摄像机和实际业务。半屋屋顶和门闩在外侧，不由这个检查覆盖。

## 正常业务及失败条件

| 建筑 | 权威触发 | 必须在同版实机核实 |
| --- | --- | --- |
| 药铺 | 原四个 Moonleaf E；前台旧配方，工房磨钵→控火→澄清三台。 | 材料不够或顺序不对不消耗第二批；失误产物和成功产物分别查权威库存；旧址不触发迁出的 E。 |
| 客栈 | 原 Counter/Sign、Keeper/Traveler/Merchant/Adventurer。 | 对话可离开并转回街，原角色和传闻不重发；相近 NPC 不误选。 |
| 粮仓 | 原 Granary 实际交付；门后左分拣右交付。 | 已装载才交付，空手拒绝，任务状态增加且不会重复收货。 |
| 杂货铺 | 新室内柜台 label Greenfall Merchant，原交易按标签及绿落层读同一 greenfall 市场；外摊不迁。 | 两处同货库存同金币，资金不足拒绝；公众一层可用。阁楼缺正式坡屋面/楼梯复验，当前不开放。 |
| 铁匠铺 | [冷区交收台](smith-salvage.authoring.v1.json)只接 Greenfall 的 `sell_monster_material`，是废料回收，不修装备、不新造折旧。`Isekai.Greenfall.Smith.Interact.ColdBench` 以确切实体名限定 UI 和权威出售请求。 | 空包无扣账；持有一份时真实减少一份 Monster Material、按原市场规则更新金币与柜台库存。普通商人仍可正常买卖；同一台拒绝非回收 offer。 |
| 半屋 | 原 roof/hearth/lock 三种 E，三套实体增量直接接原有 mask。 | 原“两项修缮”三分支、第三项拒绝、原有后续业务、重进保持；新门闩不挡通路，已修视觉不在旧址重复生成。 |

最后必须锁同一合成地形、桥 owner 与普通 Release，走真门及内外承托、双向胶囊、连续正常操作、真实事务、退出和重进；独立 L1、可见、性能、人工体验仍分别验收。本阶段无新版安装、游戏启动、存档变更或模型请求。
