# 双桥集客栈 · 南立面候选

状态：**离线候选，未替换当前 R1，也没有本候选实机画面。** R1 的普通南门来向 `NorthValleyLive08/manual-044909708.png`（同目录原始 capture manifest：2560×1600 全源，player_presentation 帧 1188）显示左前方一整段浅墙近乎无特征。取原模型复算：局部 `+Z`、宽 27m、上达本地 6.35m／世界 Y=7.45m。立面面向来路，真正的顾客入口仍在西面，不把南立面或窗做成引导玩家尝试的假门。

## 实拍与取舍（2026-11-23 JST 核对）

- [Historic England：Lacock，The Sign of the Angel 1198180](https://historicengland.org.uk/listing/the-list/list-entry/1198180)：看列表附图 Nicola Bigwood，具体摄影日期未登记，街上斜望能依连续石基层、深色结构木和上楼窗识别这家客栈；原用档案 `IOE01/03676/11` 的图位本次不可用，保留该失败，不用缩略图冒充原档。
- [Mary Chisholm 的现场照片与考察](https://www.exploringbuildinghistory.co.uk/the-sign-of-the-angel-at-lacock-late-15th-c-inn-named-after-a-gold-coin/)：`External-03` 街道斜景／一层木构与石基，发布于 2021-02-08，摄影日未登记；本轮照片直连抓取一度超时，设计以 Historic England 可开的单张补证。观察到不同开间的窗并不都一样宽；采用同屋深框、不同窗宽与两种关闭木叶，不复制本址名称、雕饰、著名拱门或近代凸窗。
- [佛兰德遗产照片库：Damme Kerkstraat 441702](https://beeldbank.onroerenderfgoed.be/images/441702)：本作整镇已核用的街道来向，延续街边较低石基和建筑靠地的收口关系。2026-11-23 再核原页；不按透视图量尺寸，不复制当地暖砖或直接借任何照片像素。这里没有沿南墙增加营业入口或假台阶，只在石基顶部做实体压顶与滴水边。

比较过 A「原墙只加窗框和纹理」和 B「一层重组石基/八个结构跨，以上楼真实阴槽、屋檐收口形成小尺度」。选 B，因为先走来的玩家看的是一整片平墙，纹理不能替代来向中的大结构。具体尺寸全部取自本作白盒和 1.8m 标尺，不从照片透视估算。西端木跨强调客人入口所在的转角，较窄、低调的东侧闭窗对应安静区域；三处窗口是**盲龛并关闭**，不伪装为从室内可打开的交互窗，也不新增玻璃、透明材质、开洞或采光。

## 可重开与资产差值

```powershell
node Res/IsekaiSandbox/GreenfallDoubleBridge/Interiors/inn/SouthElevationR1/Build-InnSouthElevation.mjs
node Res/IsekaiSandbox/GreenfallDoubleBridge/Interiors/inn/SouthElevationR1/Inspect-InnSouthElevation.mjs
```

- [可编辑分跨与尺度](south-elevation.authoring.json)，[候选绑定](binding.candidate.v1.json) `6cc7376255145983b21c327439c87935fa25faddd8ac0c5091c602cbb12b7ea6`。只允许替换 `inn-batch-architecture` 一条，原位置 `[518,1.10,-1]`、朝向、原本的门／碰撞／服务、地面和家具批次不改。
- [候选 GLB](inn-architecture-south-r1.glb) `95ed656766cd30cad21b348778ab8ec1d3cf842274b00afbf3c05ac858c3195c`，原建筑批次 `287b0009505a27d8e9fdab993eb677e70887345c43669a536e827fc70a9983af`，原 Inn 绑定 `413e5031184ab549d07f11d378325492acc4b5e70f68160de161b53ce8e954a6`，二者保持原字节。6,592→9,584 三角（保留 6,588 个原三角及逐顶点属性，只替换南墙外侧 4 个原大三角）；812,176 B，1 个架构批次，19 个材质图元，UNINDEXED；无纹理、无透明、无新增灯或约束；新增 UV 为各对象主平面 1m/单位，旧 UV 不改。石基和木跨是独立深度网格，不是贴纸或普通贴图替换。
- [Live10 原生拒绝日志](../../../../../../Docs/IsekaiSandbox/Evidence/GreenfallWholeTown20261123/NorthValleyLive10/stderr.log)及[拒绝原件](repro/live10-unaligned.glb) `84417169e4da0b37ccd591a8e76a813717aec295b2fdbb187c7f3ed6e61e602e`：原导出按 JS 字符数补齐再编码，带 `–` 的 UTF‑8 JSON 实际长 13,810 字节，BIN 起点不按四字节对齐。现改为编码后补字节：JSON 13,812 B、BIN 起点 13,840 B。独立核验拒绝旧件，并确认两者解析后的完整 JSON 与原始 BIN 字节相同。未改游戏加载器和网格，不把离线容器检查写成实机通过。
- [作者产物校验](authoring-check.json) 与 [独立三角射线核验](triangles-check.json)：三窗受测点均读出前沿与闭扇差 0.092m（到原固实封板 0.122m）；西面原门 20 个同射线首命中保持；1,876 个可接近立面样点 z=13.134–13.150m。比原外凸木柱最多多 0.0225m，不加任何地面物件、台阶或碰撞体。屋檐上方装饰最大 z=13.349m，全部在原来无法当门走入的高处；没有改变室内或门扇几何。以上不等于物理、光照或美感通过。

## 同版实机复核

1. 以 R1 已有 `517,37 → 517,29` 普通走路和同旋转/相机模式，对照同宽高比完整客户端的 player_presentation；另存该机位 `scene_color` 查墙材、石基、窗与檐。候选对照须确认同一建筑 asset hash，而非只看图片名称。走到原普通线 `515.1,13` 再看转角：在普通画面里先读石基→分跨→上窗，并能立刻认出西门仍是主入口。
2. 近景候选链 `515.1,13 → 519,15.5 → 526,15.5 → 535,15.5`，仅已由 r1 静态障碍投影预检，实际地形、原生接地和行走待证。保留转角、墙脚及上窗同角度；应看见内凹遮阴、石基和地接实，不能有浮空条、可穿肉眼的白缝或新增假提示。沿墙扫掠和低机位采样需用于判断细微可见深度是否导致接触穿模。
3. 从同一西门 `516.2,-1 → 518,-1 →` 原柜台，实际打开并确认客栈传闻，再退出原门。同窗口取室内前后视线和照明，确认未透露天空或遮住对话对象。独立记录帧时／调用数，比较南街同段，不用三角数替代帧时。此改动的图形预算为 +2,992 三角／+11 图元／+315,284 B，只比较实际看到的南立面阶段。失败只回退架构批次，不碰整个镇图。
