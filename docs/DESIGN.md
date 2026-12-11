# 設計: Bespoke Synth の XREAL AURA 移植

作成: 2026-12-12

## 目的

- Bespoke Synth の音声エンジンを AURA（Android XR、arm64）上で単体動作させる
- 各モジュールのパネルを空間に浮かべ、パッチケーブルを空間上でつなげるようにする
- GPLv3 を守る（ソースは public、配布 APK とソースのコミットを対応させる）

## 前提（調査結果）

- 上流 Bespoke Synth には Android 版が既にある（README の "Building for Android"、`scripts/android` の gradle、`Source/AndroidSupport.*`）。Python スクリプトとプラグインホストは無効。音声は JUCE（Oboe/AAudio）。
- 上流の描画は JUCE の `OpenGLAppComponent` 上で、全モジュールを 1 枚の 2D キャンバスに NanoVG（GLES2）で描いている（`MainComponent.cpp` の `render()` → `ModularSynth::Draw()` → `mModuleContainer.DrawContents()`）。
- 入力は 2D キャンバス座標のマウス／タッチ（`ModularSynth::MouseMoved` / `MousePressed` など）。
- AURA: Android 14、OpenXR 1.2 ランタイム（`/system/lib64/libopenxr.google.so`）、入力はハンドトラッキングのみ、光学シースルーの加算表示（黒は透明）。
- Android XR の OpenXR は `XR_KHR_opengl_es_enable` と Vulkan に対応。Bespoke の描画が GLES 前提なので GLES を使う。
- Android XR エミュレータはネイティブ OpenXR アプリに非対応。XR 部分の確認は実機でしか行えない。

## 方針

C++ のみで構成する。Bespoke の各モジュールが自分を描く処理（NanoVG）をそのまま使い、モジュールごとにテクスチャへ描いて空間上の板（クアッド）として表示する。約 400 種のモジュール UI を作り直さずに済む。

```
┌────────────────────── libjuce_jni.so（1 プロセス） ──────────────────────┐
│  JUCE（MessageManager / AudioDeviceManager）                              │
│   └ ModularSynth（エンジン。オーディオスレッドで Process）                 │
│                                                                           │
│  XR シェル（このリポジトリ xr/）                                            │
│   ├ XrRuntime   OpenXR インスタンス・セッション・スワップチェーン（EGL/GLES3） │
│   ├ PanelRenderer  モジュール → FBO テクスチャ（NanoVG GLES3）→ 3D クアッド │
│   ├ CableRenderer  ポート間のケーブルを 3D の曲線（チューブ）で描画          │
│   ├ HandInput   ハンドレイ・つまみ → パネル上の 2D 座標 → モジュールへ注入   │
│   └ SpatialLayout  モジュールごとの 3D 姿勢、保存・読み込み                 │
└───────────────────────────────────────────────────────────────────────────┘
```

### リポジトリ分担

- `external/BespokeSynth`（フォーク `a-kun-org/BespokeSynth`、ブランチ `aura`）: エンジン側の「継ぎ目」だけを入れる。差分は小さく保ち、上流へ還元できる形にする。
- このリポジトリ: XR シェル（`xr/`）、Android アプリのビルド（`app/`）、CI、資料。

### フォーク側に入れる継ぎ目

1. **ウィンドウなしの起動**: `BESPOKE_XR=1` のとき、JUCE のメインウィンドウ（`OpenGLAppComponent`）を作らずに `ModularSynth` を初期化し、描画は外部（XR シェル）が持つ EGL コンテキストで行う。`ModularSynth::Setup` の `OpenGLContext*` 依存を外す。
2. **モジュール単位の描画**: 指定したモジュールだけを、そのモジュールの左上を原点として描く API（例: `ModularSynth::DrawModuleIsolated(IDrawableModule*, float scale)`）。ケーブルは描かない（XR 側で 3D に描く）。
3. **入力の注入**: キャンバス座標を経由せず、モジュールのローカル座標でマウス移動・押下・解放を渡す API。2D キャンバス上でのモジュールの重なりに影響されないようにする。
4. **ケーブル操作 API**: ポート（`PatchCableSource`）の一覧と、モジュールローカルでの位置の取得。接続・切断を XR 側から行う関数。
5. **CMake フック**: 外部のソースディレクトリ（XR シェル）を `BespokeSynth` ターゲットに追加するオプション。

### 空間配置

- 初回（3D 姿勢を持たないパッチ）は、2D キャンバスの配置を、ユーザーを中心とした半径約 1.2m の円筒面に写す。キャンバスの 1px ≒ 1mm を初期スケールとする。
- 以後はモジュールごとに位置・回転・スケールを持つ。保存はパッチ（`.bsk`）に XR 用のフィールドを足すか、同名の副ファイル（`.bsk.aura.json`）に書く。上流との互換を崩さないため副ファイルを第一候補とする。
- 加算表示なので、パネル背景は暗めの半透明にし、文字は太め・大きめにする（明るい背景だと細い白字が読みにくい）。

### 入力

- ハンドレイ（OpenXR の hand interaction / aim pose）でパネルに当たった点をモジュールローカル座標へ変換し、つまみ（pinch）を左クリックとして渡す。ノブ・スライダーはつまんだままの移動で操作できる。
- タイトルバーをつまむとパネルを掴んで移動（ハンドの姿勢に追従）。両手でつまむと拡大縮小。
- ケーブル: 出力ポートをつまんで引き出し、入力ポートの上で離すと接続。ケーブル中央をつまんで引き抜くと切断。
- 手のひらを自分に向けてつまむと Android XR のシステムホームが開くので、操作は手の甲側から行う前提で UI を作る。
- 文字入力（モジュール名検索など）は後回し。初期はモジュール追加用の空間メニューで代替する。

## フェーズ

| # | 内容 | 完了条件 |
| --- | --- | --- |
| 0 | 上流の Android 版をそのまま AURA に入れる | AURA 上で 2D パネルとして起動し、音が出る |
| 1 | OpenXR シェル + ウィンドウなしエンジン | Full Space（`XR_ACTIVITY_START_MODE_FULL_SPACE_UNMANAGED`）で起動し、既定パッチの音が出て、テスト用の板とハンドレイが見える |
| 2 | モジュールのパネル化 | 既定パッチの全モジュールが空間上に見える |
| 3 | 操作 | ノブ・ボタンが手で操作でき、パネルを移動できる |
| 4 | 空間ケーブル | ケーブルが 3D で描かれ、つまんで接続・切断できる |
| 5 | 保存・モジュール追加 | 3D 配置が保存・復元され、空間メニューからモジュールを追加できる |
| 6 | CI と配布 | GitHub Actions で APK をビルドし、タグごとに Release（ソースのコミットと対応） |

## 既知のリスク

- JUCE の Android アクティビティと OpenXR の Full Space 起動の両立。JUCE の Java 側の初期化を残しつつ、OpenXR には `XrInstanceCreateInfoAndroidKHR` で JavaVM とアクティビティを渡す。アクティビティのマニフェストに `android.window.PROPERTY_XR_ACTIVITY_START_MODE` を付ける。
- `libopenxr.google.so` の名前空間制限。マニフェストに `<uses-native-library android:name="libopenxr.google.so" android:required="false"/>` が必要（ALVR の移植で確認済み）。ハンドトラッキングには実行時権限 `android.permission.HAND_TRACKING` が必要。
- NanoVG のコンテキストとフォントはスレッド・GL コンテキストに紐づく。XR の描画スレッドで作り直す。
- モジュール数が多いと FBO 描画が重い。見えていない・変化のないパネルは再描画しない、解像度を距離で落とす等で対処する。
- AURA は装着を検知しないと数秒でスリープし、XR セッションが進まない。実機確認はグラスを掛けた状態で行う。
