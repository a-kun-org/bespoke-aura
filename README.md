# bespoke-aura

[Bespoke Synth](https://github.com/BespokeSynth/BespokeSynth) を XREAL AURA（Android XR）向けに移植するプロジェクトです。モジュールのパネルを空間に浮かべ、パッチケーブルを空間上でつなぎます。音声エンジンは AURA 上で単体動作します（PC 不要）。

A port of Bespoke Synth to XREAL AURA (Android XR). Module panels float in space and are patched together with cables in 3D. The audio engine runs standalone on the device.

## 状態

初期段階です。進め方は [docs/DESIGN.md](docs/DESIGN.md) を参照してください。

| フェーズ | 内容 | 状態 |
| --- | --- | --- |
| 0 | 上流の Android 版をそのまま AURA で動かす（2D パネル） | 作業中 |
| 1 | OpenXR シェル（EGL/GLES3、Full Space）上でエンジンを動かす | 未着手 |
| 2 | モジュールごとのパネルを空間に配置 | 未着手 |
| 3 | ハンドレイとつまみ操作でノブ・ボタンを操作、パネルを掴んで移動 | 未着手 |
| 4 | 空間上のパッチケーブル（ポートからポートへつまんで接続） | 未着手 |
| 5 | 3D 配置の保存・読み込み、モジュール追加メニュー | 未着手 |

## 構成

```
external/BespokeSynth   Bespoke Synth 本体（submodule、フォーク a-kun-org/BespokeSynth）
docs/                   設計資料
```

エンジン側に必要な最小限の変更（ウィンドウなしの起動、モジュール単位の描画、入力の注入）はフォーク側に置き、XR シェル本体はこのリポジトリに置きます。

## 取得

```
git clone --recurse-submodules https://github.com/a-kun-org/bespoke-aura.git
```

## ライセンス

GNU General Public License v3.0（[LICENSE](LICENSE)）。Bespoke Synth は GPLv3、JUCE は GPLv3 の条件で利用しています。同梱・依存するライブラリのライセンスは [NOTICE.md](NOTICE.md) を参照してください。

APK を配布するときは、その APK に対応するソース（このリポジトリと submodule のコミット）を同時に公開します。

本プロジェクトは Bespoke Synth の作者や XREAL、Google とは関係のない非公式の移植です。
