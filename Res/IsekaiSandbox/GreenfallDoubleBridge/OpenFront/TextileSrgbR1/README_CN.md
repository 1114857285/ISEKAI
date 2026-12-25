# 双桥集秤棚布面：sRGB 单变量候选

本版只校正秤棚原图集中布面、包边两块纹理的编码。原作者把意图色 `#7e9677`、`#5c735a` 先转线性，再将线性数值写入声明 sRGB 的 8 位 PNG；游戏 `gltf_pbr_ps.hlsl` 按 sRGB 再解码。暗处布底因此比材质原意更暗。此候选对两块原纹理的每个 RGB 数值做线性到 sRGB 编码，保留微小纹理变化，不改名义设计色、粗糙度、世界光照或摊位造型。

实际候选 `greenfall-market-stall.glb` SHA-256 `d9d267171f59890573a907603af4a4d7fd539b7977a61ab5020bb842004f4485`。文件 **198,696 字节**，和原件一样。全部 **2,712 个三角形**、顶点、UV、法线、索引及其二进制视图和偏移相同；GLB 节点、双面材质、粗糙度 0.79 和 AABB 不变。第 2、3 个 64×64 色块（左上为原点，从 0 编号，分别 `x=128..191` 和 `x=192..255`、`y=0..63`）改色合计 8,192 像素，其余 24,576 像素及 PNG 非 `IDAT` 块完全一致。明细和原件摘要见 `textile-srgb-check.json`。

从仓库根复做；`--build` 仅生成尚不存在的候选目录，文件整体校验后才原子发布，已有目录拒绝覆盖；不带该参数只重算并比对。复做使用仍绑定原 GLB 的制作基线；正式挂载后请对照回执中的绑定哈希取原版复验，不要覆盖现有回执：

```powershell
node Tools/SettlementDesign/Build-DoubleBridgeMarketTextileSrgbR1.mjs --build
node Tools/SettlementDesign/Build-DoubleBridgeMarketTextileSrgbR1.mjs
```

当前未挂载、未启动游戏，也没改变绑定 `MarketWeigh`、货物位置、碰撞、交易或灯。下一次可见对照从旧 `NorthValleyLive15` 的柜台同脚点、普通视角取干净图和玩家合成；只换这份 GLB，检验篷底是否仍被压暗、纹理与右侧商人是否可读，交易功能保持。原 frame9568 还存在从 −Z 背侧透视看到的后柱遮挡；布面更亮不能证明柱子、照明或走法已修。
