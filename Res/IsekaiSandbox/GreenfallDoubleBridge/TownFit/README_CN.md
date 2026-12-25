# 双桥集 · 两岸房屋、朝向与地基

本目录是从签字总图派生的正式游戏内容候选，不是独立 Test World，也不是运行验收。模型和地基用同一个本地米制坐标。现役行会室内、南门、秤摊及业务对象由原正式绑定继续负责。

## 设计依据与取舍

2026-11-23 通过 `Sloten ... canal ...`、`National Trust Winchester City Mill ... exterior`、`Lacock Sign of the Angel ... frontage` 检索照片并打开出处；来源仅参考空间关系，不作为贴图或按照片猜实尺。

| 原图 | 观察及影响 | 保留的限度与复验点 |
| --- | --- | --- |
| [荷兰军事史研究所 NIMH 2011-0467，Sloten 航拍，1920–1940](https://commons.wikimedia.org/wiki/File:NIMH_-_2011_-_0467_-_Aerial_photograph_of_Sloten,_Friesland,_The_Netherlands_-_1920_-_1940.jpg)；[Sloten 地方照片页，现代 `sloten20.jpg`](https://www.sloten.nl/beelden/beelden.html) | 水道不是两张地图的接缝：岸路、桥头和沿岸街墙共同围合街区。按签字图落西岸磨坊街与北岸/东坡各自的建筑，不复制一排房子到河对岸，不移动双桥。 | 不复制城防平面或真实桥位；在南石桥来向和北木桥回望分别看两岸，桥梁接地点由同版原生测量证明。 |
| [National Trust，Winchester City Mill 与 Itchen 桥，首页主图 Phil Ripley](https://www.nationaltrust.org.uk/visit/hampshire/winchester-city-mill/the-history-of-winchester-city-mill) | 两种水边关系同时存在：近水的工作立面与桥头来向不是同一个门。`pumphouse` 正面朝晒粮院，`workshop-w1/w2` 朝西岸路线；采用宽门、通风口和短檐区分工用房与磨工宅。 | 没有在照片上量建筑，没有把水车功能写给闸棚；已批准的 `mill` 真立面、门和内装是单独工作。 |
| [Historic England IOE01/03676/11，Lacock 客栈临街面，2001-03-05](https://historicengland.org.uk/images-books/photos/item/IOE01/03676/11) | 石基和上部木构分段可在常用街角视野内辨认用途；商住沿街保持原有房屋轮廓与门窗，私人院落住宅采用较小的后退面和独立烟囱。`south-s5` 转向客栈车院，不把通路指到客栈实体里面。 | 不复制挂牌、窗格或立面细节；现役南门街只替换七个同 ID 的房基/高度，客栈实际经营和房间不被外壳替代。 |

参考的最终平面是获选签字作者稿，本次是把它正确投影到正式同世界，不作第三份拉伸或搬移布局。场地尺寸、路线与所有实际预留门仍来自作者稿；房屋只在原地块内按本作米制建造或选用。新屋顶、檐、窗框和室外闭门使用模型几何与原创材质。近看私人闭门不新增 E 提示，也不把不可进的房子称作服务点。

## 接线与复验

从项目根执行：

```powershell
python Tools/SettlementDesign/Build-DoubleBridgeTownBuildings.py --layout
python Tools/SettlementDesign/Build-DoubleBridgeTownBuildings.py --write
python Tools/SettlementDesign/Build-DoubleBridgeTownBuildings.py --check
```

`--layout` 仅作 XZ 检查与输出建模源；`--write` 消费确切的正式候选 257×257、1.125m、全精度地形源，枚举每个矩形房基与实际 h00–h11 三角网格的断点，以最上/下支撑分别建立顶面与埋脚。超出地基门限时写 `gradeBlocked`，不加载该房基、不放高方块掩盖，并用退出码 3 拒签整个标高阶段。`--check` 重算并比对字节，不开游戏。

- `town-building-fit.design.v1.json` 为 37 个地块的作者绑定：26 房屋＋11 保护面（8 个拟室内／含现役行会、2 个演示入口、1 个借竿棚）。记录全部房脸、朝向、关联道路或车院、真实轮廓和路／业务净距；保护项不新增封壳。
- `town-building-fit.v1.json` 使用正式 `assets/instances/hulls` 形状。去掉 `replaceInstanceAndHullIds` 中七项旧记录，再以素材路径及 SHA 重用已登记资源；`protected` / `gradeBlocked` 不能当可互动或获准构建的数据。地基是配合房体的可见网格，不是替代地形的全镇 Ground。
- 旧浅色房群源自 `GreenfallLakesideSetPieces.inl`＋`GreenfallLakesidePlan.inc`，使用另一原点及另一张布局。新镇不可同时渲染 `Isekai.Greenfall.Lakeside.{tavern, guild, granary, store, merchant-house, alley-house, boat-shed, market-awning}` 与新街后声称对齐；但源内包含真实旧业务相关家具和承托。应先依当前保留／已迁移列表切换可见层与碰撞，不能按一个总前缀删掉服务、传送、存档或未迁移旧室内。旧小桥和码头也只有在替代功能定位、可走和回程实证后才可下线。
- 尚未实证：新老业务实体实际碰撞与使用、真人普通视角是否读得懂两座桥和工作院、材质远景表现与递交帧率。首选复拍南门、石桥回望西岸、木桥回望北岸和秤摊转行会；户外方向、门槛踏过、Full Client 玩家图是不同证明，须保留同次原生帧身份。
