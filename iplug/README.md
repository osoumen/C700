# C700 iPlug2 版（試作・GUI なし）

旧版（VSTGUI 3 + AU SDK / VST2 SDK）から iPlug2 へ移行するための試作。エンジン（`C700Kernel` 以下）は旧版と同じソースを使い、ここにはホストとのやりとりだけを置く。GUI はまだ無い。

- 出力: AU（aumu / C700 / VeMa）、VST2（'C700'）、VST3。識別子とパラメータの番号は旧版と同じ。
- 最小 macOS: 13

## ビルド

```bash
iplug/setup.sh
```

```bash
cmake -S iplug -B iplug/build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build iplug/build -j8
```

成果物は `iplug/build/out/` に出る。iPlug2 の既定ではビルドのたびに `~/Library/Audio/Plug-Ins/` へコピーされ、インストール済みの C700 を上書きするので、`CMakeLists.txt` で無効にしてある。DAW で試すときだけ `-DIPLUG_DEPLOY_PLUGINS=ON` を付ける。

`setup.sh` は、サブモジュール（`deps/iPlug2`、`deps/vst3sdk`）を取得し、iPlug2 が SDK を探す場所（`deps/iPlug2/Dependencies/IPlug/VST3_SDK`、`VST2_SDK`）に SDK へのリンクを作る。VST2 SDK はリポジトリ内の `vstsdk2.4` を使う。

## ファイル

- `C700Plugin.cpp/h`: パラメータ、MIDI、音声出力。旧 VST2 版（`C700VST.cpp`）と同じ割り当て。
- `C700State.cpp`: 保存と復元。新しい形式と、旧 AU 版・旧 VST2 版の形式を読む。
- `engine_prefix.h`、`compat/vstgui.h`: 旧ビルドのプレフィックスヘッダ（`vstgui.h` 経由）が補っていたマクロとヘッダの代わり。
- 旧 AU 版と同じく、AU 版だけエンジンを `AU=1` でコンパイルする（旧 ClassInfo の辞書を読むため）。

## 保存形式

新しい形式は `int 'C7ST'`、`int version (=1)`、`int size` に続けて、旧 VST2 版と同じ ChunkReader 形式の状態チャンク（`C700Kernel::CreateStateChunk`）を入れたもの。パラメータだけは正規化値ではなく実際の値で入れる。AU では ClassInfo の `data` キーに、VST2 / VST3 では iPlug2 のチャンクの中に入る。

旧形式の判別:
- AU: `data` の先頭が `'C7ST'` でなければ旧 AU 版の ClassInfo とみなし、`data` を AUBase のパラメータとして読み、`pgNNN` などのキーを `C700Kernel::RestoreStateFromDict` で読む（`C700Plugin::SetState`）。
- VST2: チャンクの先頭が iPlug2 のヘッダ（`'pfft'`）でも `'C7ST'` でもなければ旧 VST2 版のチャンクとみなす。iPlug2 はヘッダの無いチャンクをバンクと単体プリセットで区別せずに渡すので、音色を1つだけ持ちパラメータを持たないものを fxp とみなす。

## 確認

`tools/c700state/statecheck.sh check` に `iplug/build/out/C700.component` と `C700.vst` を渡すと、旧版で作った基準データと比べられる（VST3 は未対応）。

## 未確認・未対応

- GUI
- VST3: DAW での動作、16チャンネルそれぞれのプログラムチェンジ（iPlug2 は MIDI のプログラムチェンジを VST3 のパラメータに割り当てない）、Cubase での VST2 からの自動置き換え（VST3 のクラス ID と、渡されるチャンクの形式）
- パラメータが変わったときのホストへの通知（`C700Plugin::ParameterSetFunc` の TODO）
- 新しい形式で保存したデータは旧版では読めない
- Windows ビルド
