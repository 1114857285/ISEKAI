# 《双桥集》水磨坊外观

用 [绿落原稿](../../../../Docs/MapBriefs20261122/GreenfallMarketTown/town-design.v1.json) 的 15×15 米 `mill`、街侧门和磨坊支渠落位；不复用旧图的位置、建筑外壳、地下、水景或房间。普通从西岸货桥过来，沿磨坊巷看到石墙上方的弯青瓦、券口和可辨的大木轮。等待新版室内实际绑定，**券洞内是真正可见的关闭工作门**，玩家可到门槛前，不注册当前门为通行入口，不伪造接待／磨谷服务。角色不应穿进门板。

实景参考：2026-11-23 查看 [National Trust 的 Winchester City Mill 与 River Itchen 原图](https://www.nationaltrust.org.uk/visit/hampshire/winchester-city-mill/the-history-of-winchester-city-mill)（主图，摄影 Phil Ripley，年份未登记）：工作面与水/桥相邻，外装靠耐水石基区分干湿体量。用于磨坊东墙轮轴和石基，不复刻平面、建筑贴图或旧图舞台。原来已认可的 [Isekai 水磨坊近景原件](../../../../Docs/MapBriefs20261122/GreenfallCanalGate/Mill/greenfall-canal-mill-near.glb) 仅精确提取轮节点的一套顶点、索引、颜色和金属粗糙度图集，均匀归一到签字直径；本轮新建的其余轮廓不拉伸旧屋。

接入 [bindings.json](bindings.json)：屋体放 `(433.5, 0.52, -28.5)`，磨轮放 `(443.1, 1.26, -26)`，均单位缩放、无旋转。轮轴 X 向、可见轴榫压入墙与两端轴承；原轮内轴重合约 0.122 米，轮径 3.10 米，轮下缘 −0.29 米对水面 −0.10 米。轮保留独立枢轴，当前没有绑定动画。9 盒只有墙/关闭门/轴承和门前同高 Ground 门槛；不把整栋、轮或新水面自动设为 Ground。屋 3116 三角 / 7 GLB 分段，轮 2572 / 1。脚本 [Build-DoubleBridgeMill.py](../../../../Tools/SettlementDesign/Build-DoubleBridgeMill.py) 是可编辑参数和生成源；从仓库根用 `python -B Tools/SettlementDesign/Build-DoubleBridgeMill.py --check` 按资产及绑定摘要逐字节复核。

新的整镇机位仍需实看：磨坊访客门正常走上门槛、看到关闭状态并原路走出；从渠岸看轮下沿与水、半侧看轴是否真实入墙及屋背落地；确认旧磨坊服务、钓鱼、场景关闭和性能不受影响。这里只交外观与物理代理，没有游戏启动、室内路线或运行验收。
