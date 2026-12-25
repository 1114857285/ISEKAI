# ISEKAI（制作中）

プレイヤーの思いつきに、世界がちゃんと応える。そういう三人称の異世界サンドボックスです。
HAL大阪　ゲーム制作学科　ゲームプログラマー専攻　李 辰業

## 動かす

このリポジトリには、ソースコードと素材だけを置いています。先に下の「ビルドする」の手順で実行ファイルを作ってから、次のどれかをダブルクリックしてください。

（日本語表示で起動します。最初の起動は、準備に少し時間がかかります）

| ファイル | 内容 |
|---|---|
| `Start-Village.cmd` | 村を作る。掲示板に書く、間取りを描いて家を建てる |
| `Start-Elements.cmd` | 水・氷・火・風などの魔法を、自分で試す |
| `Start-Showcase.cmd` | 破壊や水の場面を、順番に自動で見る |
| `Start-City.cmd` | 王都を歩く。魔王に変身して、街を壊す |

### 主な操作

共通：移動 `W A S D`、視点 マウス、一時停止 `Esc`

| 場所 | 操作 | キー |
|---|---|---|
| 村 | 掲示板に書く | 掲示板の近くで `E` |
| 村 | 羊皮紙を開いて、家を描く | `P` |
| 村 | 時間を早く進める | `N` を長押し |
| 魔法を試す | 魔法を選ぶ | `1` 〜 `8` |
| 魔法を試す | 選んだ魔法を使う | 左ボタンを長押し |
| 魔法を試す | 斬る / 丸くくり抜く / まっすぐ撃ち抜く | `9` / `0` / `-` |
| 王都 | 魔王に変身する（壊すには、先に変身が必要） | `G` |
| 王都 | 弾を撃つ（長押しで強くなる） | 左ボタン |
| 王都 | 飛び上がる / 降りる | `Space` / `Ctrl` |
| 王都 | 王都の4分の1を一度に爆破して、水を流し込む（しばらく重くなります） | `K` |
| 王都 | 見ている所に、大量の水を流す | `Q` |
| 王都 | 最初の状態に戻す | `R` |

## 動作環境

- Windows 11（64bit）
- DirectX 12 対応の GPU。確認した環境は GeForce RTX 4060 Laptop（メモリ 8 GB）

### 言語モデルについて

掲示板の文章を読み取る言語モデル（約2.7 GB）は、容量の都合で入れていません。
入れていない場合は、次のように動きます。

- 村の人の暮らしや仕事は、そのまま動く
- 羊皮紙の図面は、描いた形のとおりに建つ。言葉は「二階」「三階」など、決まったものだけを読み取る
- 掲示板に書いた文章は、読み取られない

入れる場合は、次の場所に置いてください。

| 必要なもの | 置く場所 |
|---|---|
| `Qwen3.5-4B-Q4_K_M.gguf` | `%USERPROFILE%\AiNative\LocalModels\qwen35-4b\` |
| llama.cpp b12776（Windows x64、Vulkan 版）の中身 | `%USERPROFILE%\AiNative\LocalModels\qwen35-0p8b\llama-b12776-vulkan\` |

## ビルドする

1. Visual Studio 2026 の「C++によるデスクトップ開発」を入れる
2. このフォルダーで PowerShell を開いて、次を実行する

```
powershell -ExecutionPolicy Bypass -File Tools\BuildShort.ps1 -Configuration Release -Platform x64 -OutputDirectory "$PWD\x64\Test"
```

## 主なソースコード

| 内容 | ファイル |
|---|---|
| ゲーム全体の流れ、操作 | `CrownGame.cpp` `CrownPlay.cpp` |
| 破片の計算（GPU） | `Physics/PhysicsGpuRigid.cpp`、`Res/` のシェーダー |
| 水の計算（GPU） | `Physics/PhysicsGpuWater.cpp` `Physics/PhysicsGpuFlip.cpp` |
| 魔法と材質の値、反応 | `Physics/PhysicsElements.h` `CrownElements.cpp` |
| 村の人の一日 | `CrownLife.inl` `CrownWorld.inl` |
| 手描きの線から家へ | `CrownSheet.inl` |
| AIへの質問と、答えの確認 | `WorldWill.cpp` `LocalMind.cpp` |

## 使用している外部ライブラリ

Jolt Physics、Dear ImGui、llama.cpp、NVIDIA Streamline。それぞれのライセンスは `ThirdParty` の中にあります。

## 使用している素材

- 地面の画像　ambientCG（CC0）
- 粒子の画像　Kenney「Particle Pack」（CC0）
- 一部の動き　Adobe Mixamo（独自の骨格に変換）

## AIのコーディングツールについて

コードの多くは、Claude Code と Codex に書いてもらっています。
何を作るか、どの方法で作るか、動かした結果に問題がないか、どこを直すか。それを決めるのが自分の仕事です。

## このリポジトリに入っていないもの

- 実行ファイル　容量が大きいため、入れていません。
- 攻城戦　別バージョンで制作中です。プレイ動画でご覧ください。
- 再配布できない素材　学習用に使った市販・配布モデル、Mixamo の元データ、環境画像の一部は外しています。上の4つの起動ファイルには影響しません。
