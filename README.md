# bespoke-aura

[Bespoke Synth](https://github.com/BespokeSynth/BespokeSynth) を XREAL AURA（Android XR）向けに移植するプロジェクトです。モジュールのパネルを空間に浮かべ、パッチケーブルを空間上でつなぎます。音声エンジンは AURA 上で単体動作します（PC 不要）。

A port of Bespoke Synth to XREAL AURA (Android XR). Module panels float in space and are patched together with cables in 3D. The audio engine runs standalone on the device.

## 状態

初期段階です。進め方は [docs/DESIGN.md](docs/DESIGN.md) を参照してください。

| フェーズ | 内容 | 状態 |
| --- | --- | --- |
| 0 | 上流の Android 版をそのまま AURA で動かす（2D パネル） | 作業中 |
| 1 | OpenXR シェル（EGL/GLES3、Full Space）上でエンジンを動かす | 実装済み・実機未確認 |
| 2 | モジュールごとのパネルを空間に配置 | 実装済み・実機未確認 |
| 3 | ハンドレイとつまみ操作でノブ・ボタンを操作、パネルを掴んで移動 | 実装済み・実機未確認 |
| 4 | 空間上のパッチケーブル（ポートからポートへつまんで接続） | 実装済み・実機未確認 |
| 5 | 固定パネル（下部バー・手の甲メニュー）、長押しのモジュール追加メニュー、保存・読み込み | 実装済み・実機未確認 |

### 既知の問題: セッションが FOCUSED にならない（対処済み・実機未確認）

AURA 実機（2026-12-13）で、セッションが VISIBLE のまま FOCUSED にならず、ハンドの入力（aim pose・pinch）が届かない問題が見つかりました。システムのホームも前面に残っていました。原因の仮説は、JUCE の 2D デスクトップウィンドウ（入力を受けるパネル）が Full Space のアプリに残っていることです。対処として、XR ビルドでは JUCE のウィンドウを画面に出さないようにしました（フォーク側 `Main.cpp`）。あわせて、VISIBLE から 3 秒で FOCUSED にならない場合の警告と、FOCUSED 後のインタラクションプロファイル・入力の有無のログ（`bespoke-xr` タグ）を追加しています。この対処が効くかは実機で未確認です。

## 操作（AURA、ハンドトラッキングのみ）

- **レイとピンチ**: 手の向きのレイが壁（モジュールが並ぶ円筒）に当たった所にカーソルが出ます。親指と人差し指をつまむ（ピンチ）とクリック。ノブ・スライダーはつまんだまま手を上下に動かします。ケーブルはポートをつまんで引き出し、相手の上で離します。
- **下部のバー**: 視界の少し下に付いてくるバー。STOP/PLAY（音声の一時停止と再開）、SAVE（現在のファイルに上書き。無ければデータフォルダの `savestate/` に日時の名前で保存）、LOAD（`savestate/` の .bsk の一覧から選んで読み込み。Prev/Next でページ送り）、RECENTER（今向いている方向にパッチの中心を取り直す）。結果は右端に数秒出ます。
- **手の甲メニュー**: 左手の甲を自分（顔）の方へ向けると、手の甲の上に小さなメニューが出ます。右手のレイとピンチで押します。Audio ON/OFF、New patch（確認のためもう一度押す）、Wall −/＋（壁の大きさ）、Recenter。掌を自分に向けるとシステムのホームが開くので、掌ではなく**手の甲**です。
- **モジュールの追加**: 何もない所を指してピンチしたまま約 0.6 秒（手をほとんど動かさずに）待つと、その場所に円形メニューが開きます。カテゴリを選び、次の一覧からモジュールを選ぶと、その場所に追加されます。メニューの外をピンチするか、しばらく触らないと閉じます。
- ログは `adb logcat -s bespoke-xr`。

## 構成

```
external/BespokeSynth   Bespoke Synth 本体（submodule、フォーク a-kun-org/BespokeSynth）
android/                Android ビルド用のラッパー gradle プロジェクト（submodule のソースを参照）。android/app/src/xr に XR 用のマニフェスト追加分
xr/                     XR シェル（C++17）。OpenXR セッション、EGL/GLES3、モジュールのパネル描画、ハンドレイ。フォークの BESPOKE_XR ビルドに取り込まれる
scripts/                ローカルビルド用スクリプト（build-android.cmd）
.github/workflows/      CI（build-android.yml: ビルドと Firebase App Distribution への配信）
docs/                   設計資料
```

エンジン側に必要な最小限の変更（ウィンドウなしの起動、モジュール単位の描画、入力の注入）はフォーク側に置き、XR シェル本体はこのリポジトリに置きます。

## 取得

```
git clone --recurse-submodules https://github.com/a-kun-org/bespoke-aura.git
```

## ビルド

`android/` は上流 Bespoke Synth の Android ビルド（`external/BespokeSynth/scripts/android`）を包むラッパーです。Manifest・Java・リソース・`CMakeLists.txt` は submodule のものをそのまま参照し、applicationId（`com.akun.bespokeaura`）、アプリ名（Bespoke AURA）、バージョン、署名、出力先（`build/`）だけを差し替えています。

必要なもの: JDK 17、Android SDK（`platforms;android-35`、`ndk;27.2.12479018`、`cmake;3.31.6`）。Windows では加えて Visual Studio 2022（C++ ツール。JUCE の juceaide がホストコンパイラを使う）、Linux では `libfreetype6-dev libfontconfig1-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libasound2-dev`。

- Windows: `scripts\build-android.cmd`（vcvars64 を通して `assembleRelease` を実行。`JAVA_HOME` / `ANDROID_HOME` 未設定なら既定値を使う）
- Linux: `./android/gradlew -p android assembleRelease`

出力は `build/android/app/outputs/apk/release/`。`-PversionCode=<整数>`（既定 1）、`-PversionName=<文字列>`（既定 0.1.0）で上書きできます。署名用の環境変数 `BESPOKE_AURA_KEYSTORE`（ファイルパス）、`BESPOKE_AURA_KEYSTORE_PASSWORD`、`BESPOKE_AURA_KEY_ALIAS`、`BESPOKE_AURA_KEY_PASSWORD` があれば release をその鍵で署名し、無ければ debug 鍵で署名します。

## CI / 配信

`.github/workflows/build-android.yml`（GitHub ホストランナー ubuntu-24.04）が、main への push、main 向け PR、手動実行で APK をビルドします。

- 同じ ref の古い実行はキャンセルされます。versionCode は `github.run_number`、versionName は `0.1.<run_number>` です。
- PR（fork 含む）は Secrets を使わず debug 鍵で署名し、APK を Artifacts に保存するだけです。
- main への push と手動実行は release 鍵で署名します。main への push で鍵の Secret が無いと失敗します（署名が変わると更新インストールできないため）。
- APK は Artifacts に 30 日間保存されます。main への push では、Firebase App Distribution の `internal` グループへ配信します。リリースノートには、GPL のソース対応として本リポジトリと submodule のコミットを入れます。

必要な Secrets:

| Secret | 内容 |
| --- | --- |
| `ANDROID_KEYSTORE_BASE64` | リリース用キーストア（base64） |
| `ANDROID_KEYSTORE_PASSWORD` | キーストアのパスワード |
| `ANDROID_KEY_ALIAS` | 鍵のエイリアス |
| `ANDROID_KEY_PASSWORD` | 鍵のパスワード |
| `FIREBASE_APP_ID` | Firebase アプリ ID |
| `FIREBASE_SERVICE_ACCOUNT_JSON` | App Distribution 用サービスアカウントの JSON |

## ライセンス

GNU General Public License v3.0（[LICENSE](LICENSE)）。Bespoke Synth は GPLv3、JUCE は GPLv3 の条件で利用しています。同梱・依存するライブラリのライセンスは [NOTICE.md](NOTICE.md) を参照してください。

APK を配布するときは、その APK に対応するソース（このリポジトリと submodule のコミット）を同時に公開します。

本プロジェクトは Bespoke Synth の作者や XREAL、Google とは関係のない非公式の移植です。
