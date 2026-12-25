# IsekaiSandbox 特效资源

这个目录存放 Nara 自研粒子系统使用的 `.dxvfx` 图资源。

## 500v500 魔法战场

- `magic_projectile_trail.dxvfx`：普通魔法士兵的细电弧拖尾、速度火花和脱落微粒。
- `magic_bolt_impact.dxvfx`：普通单体魔弹的白热点火、蓝色针状飞溅和余烬。
- `magic_area_impact.dxvfx`：普通范围魔法的多方向爆发、交叉碎片和细分叉电弧。
- `elite_cleave.dxvfx`：精英剑士的大范围剑气火花、交叉切割碎片和贴地飞溅。
- `elite_melee_mobility.dxvfx`：精英剑士冲锋、突进时的针状速度火花、贴地碎屑和极细尾流。
- `elite_magic_trail.dxvfx` / `elite_magic_impact.dxvfx`：精英魔法师的紫金螺旋星屑拖尾与高密度奥术爆裂。
- `elite_arrow_trail.dxvfx` / `elite_arrow_impact.dxvfx`：精英弓箭手的翡翠速度火花，以及由白热火焰碎片、内层火舌、热烟体积、范围地火、穿刺与跳弹飞溅组成的爆炸箭复合冲击；地火以多个小纹理簇分散覆盖真实 AOE，不拉伸单张面片。
- `battlefield_heal.dxvfx`：普通/精英医疗的绿色治疗领域，以 GPU 分散的微型火花、星屑和细生命丝覆盖真实治疗范围，不使用整片圆盘。
- `battlefield_revive.dxvfx` / `battlefield_revive_target.dxvfx`：仅精英医疗兵可触发的翡翠绿范围回魂与逐目标起身效果。绿色火焰纹理碎片、生命丝状火花、符文星屑和 Cube 灵魂碎片从脚下向上重组身体；逐目标 Graph 不再复用普通治疗，也不使用 Ribbon 或覆盖身体的大面片。
- `player_riftstep_slash.dxvfx` / `player_afterimage_reversal.dxvfx`：主角突进与反击的青白裂隙、紫蓝残影碎片和方向性细剑丝。
- `player_kings_cleave.dxvfx` / `player_starwheel_cyclone.dxvfx` / `player_heavenfall_breaker.dxvfx`：主角大范围战技的金色王者横扫、紫青星轮和红金破阵下砸，分别匹配真实攻击范围。

全部战斗 Graph 的第一发射器必须命名为 `readable_base_*`，并使用 `Alpha` 混合建立高不透明度的属性底色；运行时会保证其初段/中段 Alpha、尺寸和最低发光强度。后续 `Additive` 火花负责高光，Smoke 只能作为辅助。这条规则不增加额外发射器或粒子数量，避免为了可见性重新制造爆发峰值。

这些战场特效以高纵横比 `Spark` 粒子为主体，组合锥形速度、重力、阻力、Curl Noise、Vortex、Orbit、生命周期颜色/尺寸/亮度曲线。`Ribbon` 只用于极细的连续拖尾或分叉电弧，不使用大面积 `SoftDisc`、`Ring`、`Slash` 或烟雾面片充当主体。

普通兵效果控制持续时间和基础粒子数量，保证大规模战斗可读性；精英效果使用更高密度、更长火花和更鲜艳的白热—主色—暗色渐变，使其在混战中明显高于普通兵。Graph 的 `burstCount` 与 `spawnRate` 是基础密度，运行时只在发射器层应用一次全局粒子数量倍率；单粒子层固定为一份，避免把倍率重复成 CPU 粒子复制。

默认表现档使用 131072 个常驻 GPU 粒子槽、16384 条每帧紧凑 Spawn Command，并完整应用 HDR、Alpha、粒子数量与尺寸可见度倍率。Full-fidelity 模式只关闭爆发延迟与透明粒子抽稀；GPU Pool、Compute 模拟和 ExecuteIndirect 绘制始终保持启用。

战场魔法弹与精英爆裂箭会在当前目标附近搜索敌军密集区域，以覆盖人数最多的位置作为地面爆点。精英爆裂箭使用高抛弹道落向目标区域；所有 AOE 命中特效都以地面法线向上生成白热核心、第一波高速放射火花和后续重力碎屑。

旧动作游戏 slash 素材包、Niagara 导入素材和地形绑定特效不属于当前沙盒默认启动资源；需要恢复时应作为独立素材包接入。

## Niagara 素材边界与按需恢复

正式战斗图是 Isekai 自己的表现设计，不是同名 UE 系统的逐帧复制。不要用材质编辑器预览球、glTF 的 `*_BaseColor.png` 或另一张同名近似纹理填缺项。也不要因为图片叫 `4x4` 就改写发射器：Kenney 的同一张图集有许多**固定图标**；Slash Electric 的三个实际 T3D 渲染器均指定 **2×2**。格数、起始帧、帧数、混帧是不同字段。

`niagara_material_previews.tsv` 只登记作者在 Isekai **预览**中采用的“完整 UE 材质对象路径 → 一个原始纹理”映射，不声称重建该材质的节点、透明度或动态参数。例：`NS_Sword_Fire:Fire_0` 的源渲染器使用 `MI_OilFire_8x8_Inst`、8×8、禁用混帧；本地油火原图为 **2048×4096**（每格 256×512），不能拿 1×1 火焰遮罩代替。两个烟尘渲染器的材质未绑定，不使用预览球兜底。该附件不是启动游戏的依赖。

有权使用 Slash 导出包的开发者可以在仓库根目录恢复**单张**已登记纹理。先校验；仅传 `--install` 才补缺并再次校验。不会覆盖已有文件、下载素材或复制整个商业包。未确认分发权之前，不要将可选原始 PNG 或 UE 包推送到远端。

烟层未绑定的具体原因（2026-11-20）：`NS_Sword_Fire.T3D` 的 `ember_Black_5` 和 `ember_Black001_1` 均直接引用 `MI_smoke_01_Inst`，但只到材质对象为止。配套 Niagara JSON 的直接纹理依赖为空。HAL 原导出 `slash/material` 的 124 个文件中，唯一的材质节点 T3D 是 `MF_Gradation_Cheap`；烟层的父级候选与实例均只提供 glTF、几何 bin 及一张 1024×1024 的 BaseColor。实例 glTF 使用 `EditorSphere` 网格、unlit、MASK，未保留父材质连线与参数覆盖。两张 BaseColor 解码为 32 位 BGRA 后与 `slash/texture` 中全部 37 张 PNG 逐图比较，均无尺寸＋像素哈希匹配；不能据此证明哪一张是源采样纹理。取得原 MI 的父链、纹理参数名/通道和表达式或获验证的材质烘焙之前，保持未绑定，不用烟圈替代。

```powershell
py Tools/Unreal/RestoreIsekaiVfxTexture.py T_oilFire_01_4k.PNG --source-dir "D:/HAL/DX22/dx11pbr/Direct3D12PBRRenderingC/Res/Effects/slash/texture" --install
py -B Tests/test_shipped_vfx_assets.py
```

从同一份有权使用的 HAL 导出，把火剑、电剑都装进现有 VFX Editor 图库：

```powershell
Tools/Unreal/Install-IsekaiSlashPreviews.ps1 -ExportRoot "D:/HAL/DX22/dx11pbr/Direct3D12PBRRenderingC/Res/Effects/slash"
```

在图库选择 `LocalImports/NS_Sword_Fire.dxvfx` 或 `LocalImports/NS_Sword_Electric.dxvfx`。安装走引擎同一转换器；同目录有每图的 `.source.json`（未解析层及警告）和哈希收据。重复安装不重写相同文件，不覆盖陌生图或手改图。需要保留修改时，把该图另存到自己的路径。该目录不会随 Git 分发。

火剑保留三层源记录：仅有审核纹理的油火层提交绘制；两层烟尘的生成率仍保留，但不再用程序烟雾假装源材料。电剑保留两层源记录：绘制有真实纹理绑定的电弧层，不支持的尖刺网格默认不绘制。T3D 的 `spiky` 明确使用 `SM_GroundAttack_01`（原 GLB 为 153 顶点、223 个三角形）并将材质覆盖为 `MI_ElecOrb_01`。通用发亮立方体没有这种轮廓和覆盖材质。独立检查确认电弧原 PNG 为全不透明的黑底灰度遮罩；其 Alpha 不能直接解释为整块发光。报告与收据会区分参与绘制和暂缓绘制的层；这不是完整还原，只有支持相应源网格／材质后才能解除限制。

2026-11-19 核对 [Epic Niagara Renderer Reference](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-module-reference-for-niagara-effects-in-unreal-engine) 与 [Niagara Baker](https://dev.epicgames.com/documentation/en-us/unreal-engine/niagara-flipbook-baker-quick-start-guide-in-unreal-engine)：按实际 renderer 读取行列与子图索引，不由贴图名推断；来源纹理不是 Baker 对**整套效果**在相同相机/时间的渲染证据。离线回归检查正式图的发射器、曲线、资源与图格；仍需分别检查玩家视角效果和 UE 参考帧。
