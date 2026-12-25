# PhysicsAI：AI 物理预测管线

<!-- AI_NAV_PHYSICS_AI -->

用本作自己的物理模拟当老师，训练图神经网络模拟器（GNS 类），推理在 DX12 计算着色器里做，数据不出显存。用途已由玩家确定：画面外和远处的物体交给 AI，省掉看不见的计算。

## 流程

1. **数据：** `Tools/RunPhysicsPileBench.ps1 -Export file.trj` 用游戏现有的 Jolt 碎块世界生成轨迹（PHYSTRJ1 格式，见 `trj.py`）。
2. **训练：** `train.py` 读轨迹，按半径建图，训练一个小 GNS，预测下一个记录间隔内每块的速度变化。
3. **导出：** 权重写成 `gns_weights.bin`（float32，布局见 `gns.py` 的 `LAYOUT`），同时写一组参考输入输出 `gns_case.bin`，供 HLSL 对拍。
4. **推理：** `Res/physics_gns.hlsl`，由 `Tests/PhysicsGnsInferenceTests.cpp` 在无窗口的 D3D12 设备上运行：先和 Python 参考输出对拍，再在大图上测耗时。

## 当前状态和限制（2026-12-18）

- 本机没有 PyTorch。为了不下载任何东西，训练先用 numpy 加一个很小的反向求导实现（`autograd.py`）。模型很小（隐层 32、两轮消息传递），用来打通管线和测推理耗时，不是最终模型。
- 装上 PyTorch 后，只需重写 `train.py` 的训练循环；权重布局和 HLSL 不变。
- 现在只预测一个记录间隔（1/30 秒）。长跨度预测和最终状态预测（画面外的主要用法）在第 3 阶段之后用本作的颗粒体数据训练。

## 扩展点 `AI_NAV_PHYSICS_EXTEND`

- 改隐层宽度或消息传递轮数：同时改 `gns.py` 的 `LATENT`、`STEPS` 和 `Res/physics_gns.hlsl` 的同名常量，`LAYOUT` 会自动给出新的偏移。
- 加输入特征：改 `gns.py` 的 `NODE_IN` / `EDGE_IN` 和 `node_features` / `edge_features`，HLSL 读同样的打包格式。

## 画面外碎块的落点（AI_NAV_FRACTURE_FORESEE，2026-12-24）

`foresee.py` 训练 [FractureForesee.h](../../FractureForesee.h) 用的小网络（7 输入，两层各 20 个 tanh，4 输出，共约 700 个参数）。

1. 收样本：设 `DX12_CROWN_TEACH=<csv 路径>` 跑一场倒塌（最好不灌水：`DX12_CROWN_BENCH_DRY=1`），停稳的碎块每块写一行。
2. 训练：`python -I Tools/PhysicsAI/foresee.py 样本.csv --out FractureForeseeWeights.h`，约半分钟。
3. 重新编译，跑 `Tools/TestPhysicsCore.ps1`，`TestForesee` 核对游戏里算出的与训练时一致。

首版用 7891 条样本：预测的一倍散布内落了 75%（正态应为 68%），两倍内 95%；整堆沿前进方向的散布 56 m，求解器是 63 m。
