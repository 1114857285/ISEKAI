# 双桥集 · 秤台侧货物

**可编辑候选，未绑定游戏。** 一组走近可看的静态货物，用于既有 `MarketWeigh` 工作侧：开口柳筐放待称散货，浅木箱放整理过的货，低木托上的扎绳封包代表称后待交付。三者靠轮廓和开口／封口来区分，不新增商人、任务、物品状态或第二台秤。不把这些道具摆到顾客等候面。

## 实景参考与取舍

2026-11-23 核对原页。未保存原图、描图、采样配色或使用照片作为纹理。

- [Historic England 档 JRC01/01/101/026](https://historicengland.org.uk/images-books/photos/item/JRC01/01/101/026) 记录 Castle Combe 的市心和后方客栈，但档案页当前没有可看原照；用 [Rob Farrow 同地点街面照片](https://www.geograph.org.uk/photo/3645785) 补图（2013，从街面北望）。参考街面仍能从有顶节点的侧边绕行；货物收在既有摊位一侧，不借石十字、原屋顶或平台形制。
- [Damme 官方图集](https://www.visitdamme.be/damme-verkennen) 对照地点与市政厅位置；原页的 Kerkstraat／Stadhuis 预览链接未取到，改用摄影者 [Anton Raath 的同址书市实照](https://commons.wikimedia.org/wiki/File:Book_market_in_front_of_the_Damme_town_hall,_Belgium.jpg)（2018，市政厅来向），借摊与街沿之间的工作面／穿行面关系。书市不证明历史秤具或食物包装的做法；[Damme 市政府的当代摊位尺度](https://www.damme.be/thema/3122/wekelijkse-markt)只作路面留白参照，没把现代整摊尺寸套给货组。
- [英国乡村生活博物馆，物件 64/18](https://www.reading.ac.uk/adlib/Details/collect/4767) 记载市场搬运用柳筐的用途，约高 31 cm、直径 49 cm。游戏筐身约高 32 cm、宽 57 cm；提环、箱与封包是本作做法，不重制该藏品。

## 文件与放置边界

- [单一候选 GLB](double-bridge-market-goods.glb) · [实测包围、分件范围、三角与材质](market-goods.manifest.json) · [可编辑 Python 参数源](../../../../Tools/SettlementDesign/Build-DoubleBridgeMarketGoods.py)。
- 源坐标米制 Y-up、最低面 Y=0；面向玩家的敞口侧为 +Z，模型内 +X 是从散货到封包。包围尺寸约 **1.804 × 0.567 × 0.565 m**（宽×高×进深）。三件合为同一个批次资产、五个材质段；可改作者脚本里的三个构件，再重复生成。没有自动尺寸归一化、玻璃、发光、外链纹理或碰撞。
- 与 [现役摆位](../street-binding-data.v6.json) 核对：秤棚 `MarketWeigh` 在 XZ `(490,-23)`，`MarketWeighBench` 包络 X `[488.55,490.45]`。可先试东侧保留负空间，**离线试放假设**为中心 XZ `(491.55,-22.44)`、yaw=π：AABB X `[490.631,492.435]`、Z `[-22.749,-22.184]`，平面与现有秤桌代理分开约 0.18 m，且不落在现有市场来回测试的 Z≈−25.15 顾客线上。不是已选正式位置；应以真实支撑高度、棚柱遮挡、商人移动包络和市集保护路幅判断，禁止凭此直接签通行。
- 最低回验：在同构建同来向，从原南门进、市场拐弯和正常交易站各取普通画面。无提示仍应看出开口收货端与封口交付端，同时秤、商人、后续去向不能更难看见。接着按原 E 完成交易/取消并回去：不改正常成交对象，保护路幅与主要出入路径；若要给货物加阻挡，重新核两向胶囊及来路，且不能让物品没有碰撞却显得能堵门。若某个货件被棚柱或货桌吞没，先旋转／移正这个紧凑组，不撒向街中。

```powershell
python Tools/SettlementDesign/Build-DoubleBridgeMarketGoods.py --write
python Tools/SettlementDesign/Build-DoubleBridgeMarketGoods.py --check
```

作者校验读回真正的索引、AABB、单位法线、三角绕序、非退化 UV 和原始纹理；本机 Blender 另行导入看网格与材质。它们都是离线资产验证：无游戏画面、原生碰撞／帧时回执、当前艺术采纳或场景接线。
