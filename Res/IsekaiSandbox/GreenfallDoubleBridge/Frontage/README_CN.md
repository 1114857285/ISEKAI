# 双桥集南门街沿 · 独立网格候选

站在南门内侧看向市集时，现有主路的浅色砖一直延伸，但临街房屋前是突然变色的空地。此次保持南门、住铺和去市集的动线原位，只补两侧低矮排水石线与窄步行沿。西侧在河湾回路前收窄，东侧在房屋地块的接缝处逐段转宽；没有统一高马路牙，也不加柱子、栏杆或新的碰撞。

参考：2026-11-23（JST）实看佛兰德不动产遗产局 [Kerkstraat 14 馆藏 441702](https://beeldbank.onroerenderfgoed.be/images/441702) 的[道路实拍拼片](https://beeldbank.onroerenderfgoed.be/images/441702/content/medium)（1978-03-01，右下街道来向），以及 Everything Brussels [Damse Poort 街边照片](https://www.everythingbrussels.be/user/pages/05.day-trips-from-brussels/damme-a-gem-at-a-stones-throw-from-bruges/BE-damme-3.jpg)（现代，具体拍摄日不明）。档案显示住宅前连续的窄石边带和贴街墙面，现代图能看出路面与门前铺装的低差以及路口顺接。Visit Damme 的 [Damme verkennen / Kerkstraat](https://www.visitdamme.be/damme-verkennen) 目录能在检索中找到，但原页面请求超时，未把它作为已核照片。 [官方街道档案](https://inventaris.onroerenderfgoed.be/themas/9224) 用于核对石路、错落街沿与次巷关系。交通设施、围栏尺度、现代画面细节都不照搬；没有复制参考图片的像素或把透视估计当测量。

源坐标（米）：镇图以 `[123,150] → [123,132]` 为首直段；内沿距主路线中心 2.82 m。西沿 `z=136.65–147.70`、最宽 2.11 m；东沿 `z=133.68–147.72`、最宽 2.09 m。到 5.4 m 主路的双侧保护边缘各留 0.12 m；离半屋巷保护边缘至少 0.78 m、离河湾回路保护边缘至少 1.53 m、离任何签字建筑地块至少 0.07 m。绿落原坐标转换不变：世界 XZ = 镇图 XZ + `[394,-113]`。网格建议位姿 `[517,0,30]`、无旋转、无缩放。门与服务点、室内、现有坡面和草皮均未更改。

设计源为 [Build-DoubleBridgeFrontage.mjs](../../../../Tools/SettlementDesign/Build-DoubleBridgeFrontage.mjs)。它精确按 1.125 m 地形单元与实际 00↔11 索引切网格；保留既有物理地面，只将渲染石沿压到地面以上约 2.3–27.0 mm。原创建模和 256px 原创石砖纹理，可直接更改站点、材质或纹理生成参数后重建。米制 UV 160px/m；四种材质共用同一嵌入 sRGB 贴图，623 面、959 顶点，约 100 KB。没有新增碰撞代理或可互动点。

只读回归：在仓库根运行 `node Tools/SettlementDesign/Build-DoubleBridgeFrontage.mjs`。验收读取保存后的 GLB 索引、法线、UV、PNG 头与世界坐标；独立对编码后三角形在 XZ 上再核主支路与建筑，13,083 个三角点核对地形贴合。首次生成加 `--build`，拒绝覆盖已存在资产；候选修订应保留旧版本或经使用方确认后重建。精确哈希、尺寸、路与地块间隔见 [manifest](frontage.manifest.json)。

当前只交资产候选，未进游戏。正式接线后应以南门普通入口，用 [原版同向实机](../../../../Docs/IsekaiSandbox/Evidence/SceneLifecycle20261123/AuthoredBusiness05/manual-014528252.png) 对照。重点看脚下材质锐度、掠视角有无闪烁、东侧窄地块过渡是否自然、两侧沿边能否无绊脚走过；同时确认半屋回程、河湾小路、原南门出入和帧时不退化。GLB 结构与离线地形成立不能替代同版普通入口实走。
