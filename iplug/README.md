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

`setup.sh` は、サブモジュール（`deps/iPlug2`、`deps/vst3sdk`）を取得し、iPlug2 にパッチ（下記）を当て、iPlug2 が SDK を探す場所（`deps/iPlug2/Dependencies/IPlug/VST3_SDK`、`VST2_SDK`）に SDK へのリンクを作る。VST2 SDK はリポジトリ内の `vstsdk2.4` を使う。

## iPlug2 へのパッチ

`patches/iPlug2-*.patch` を `setup.sh` が iPlug2 に当てる（当て済みなら何もしない）。サブモジュールが記録するのは iPlug2 のコミットだけで、パッチを当てた作業ツリーの変更は `.gitmodules` の `ignore = dirty` で無視する。iPlug2 を更新するときは、パッチが当たるか確かめる。

- `iPlug2-au-user-preset-name.patch`: AU で、ホストがユーザープリセット（`kAudioUnitProperty_PresentPreset` の番号が負）として設定した名前と、ClassInfo の `name` を保ち、`PresentPreset` と ClassInfo で返す（AUBase と同じ動き）。iPlug2 の元の実装は名前を捨てていて、`auval` が "Preset name is not retained in retrieved class data" と警告していた。`C700Plugin::GetState` / `SetState` は、これが追加する `HasAUUserPreset` / `GetAUUserPresetName` / `SetAUUserPresetName` を使う。iPlug2 本家にプルリクエストするかは未定。

パッチを作り直すときは、`deps/iPlug2` で変更してから `git -C iplug/deps/iPlug2 diff > iplug/patches/<名前>.patch`。

## ファイル

- `C700Plugin.cpp/h`: パラメータ、MIDI、音声出力。旧 VST2 版（`C700VST.cpp`）と同じ割り当て。
- `C700State.cpp`: 保存と復元。新しい形式と、旧 AU 版・旧 VST2 版の形式を読む。
- `C700VST3.cpp`: VST3 での MIDI チャンネルごとのプログラムチェンジ（下記）。
- `engine_prefix.h`、`compat/vstgui.h`: 旧ビルドのプレフィックスヘッダ（`vstgui.h` 経由）が補っていたマクロとヘッダの代わり。
- 旧 AU 版と同じく、AU 版だけエンジンを `AU=1` でコンパイルする（旧 ClassInfo の辞書を読むため）。

## 保存形式

新しい形式は `int 'C7ST'`、`int version (=1)`、`int size` に続けて、旧 VST2 版と同じ ChunkReader 形式の状態チャンク（`C700Kernel::CreateStateChunk`）を入れたもの。パラメータだけは正規化値ではなく実際の値で入れる。AU では ClassInfo の `data` キーに、VST2 / VST3 では iPlug2 のチャンクの中に入る。

旧形式の判別:
- AU: `data` の先頭が `'C7ST'` でなければ旧 AU 版の ClassInfo とみなし、`data` を AUBase のパラメータとして読み、`pgNNN` などのキーを `C700Kernel::RestoreStateFromDict` で読む（`C700Plugin::SetState`）。
- VST2: チャンクの先頭が iPlug2 のヘッダ（`'pfft'`）でも `'C7ST'` でもなければ旧 VST2 版のチャンクとみなす。iPlug2 はヘッダの無いチャンクをバンクと単体プリセットで区別せずに渡すので、音色を1つだけ持ちパラメータを持たないものを fxp とみなす。

## VST3 のプログラムチェンジ

VST3 には MIDI のプログラムチェンジのイベントが無く、ホストはパラメータの変更として送ってくる。そのため VST3 版にだけ、MIDI チャンネルごとのプログラムチェンジ用パラメータ（"Program Change Ch1"〜"Ch16"、タグ 0x7000〜0x700F）を置く。

- 各パラメータは、チャンネルごとのユニット（"MIDI Ch 1"〜"16"）に入れ、`kIsProgramChange` を付ける。ユニットには128個のプログラムリストを付け、名前はカーネルの音色名から返す。`getUnitByBus` でチャンネルとユニットを対応させる（Cubase などの方式）。
- `IMidiMapping` で `kCtrlProgramChange` を問い合わせてくるホストにも、同じパラメータを返す。
- 受け取った値は、旧 VST2 版で MIDI のプログラムチェンジを受けたときと同じく、`C700Kernel::HandleProgramChange` にサンプル位置付きで渡す。Program パラメータ（`kParam_program` など）は変えない。保存もしない。
- iPlug2 はパラメータのキューの最後の値しか使わないので、`C700Plugin::process` で全ての値を先に読む。

## VST2 版からの置き換え（VST3）

Cubase などは、VST3 のクラス ID が VST2 版から決まる値のとき、その VST3 を VST2 版の置き換えとして扱い、VST2 で保存したプロジェクトを VST3 で開く。

- クラス ID は `config.h` の `VST3_PROCESSOR_UID` / `VST3_CONTROLLER_UID`。Steinberg の VST2 ラッパーと同じ規則で、VST2 の Unique ID（'C700'）と旧 VST2 版のエフェクト名（"C700VST"）から決めている（プロセッサは `56535443373030633730307673740000`）。一度リリースしたら変えないこと。
- 置き換えのとき、ホストは VST2 の状態を fxb 形式（前に `'VstW'` ヘッダが付くことがある）で `setState` に渡す。`C700Plugin::setState`（`C700VST3.cpp`）でこれを判別し、中のチャンクを旧 VST2 版の形式として読む。それ以外は iPlug2 の処理に任せる。
- fxb の予約領域（128 バイト）は、旧 C700 の fxb のように version 0 でも存在する。SDK の `tryVst2StateLoad` は version 0 のときこれを読み飛ばさないので、ここでは version 0 だけ両方の位置を試す。

## カーネルが変えたパラメータの通知

カーネルは、編集中のプログラムを変えたとき（そのチャンネルの Program パラメータ）と、EQ のバンドを変えたとき（FIR 係数 `kParam_fir0`〜`7`）に、自分でパラメータを書き換えて `ParameterSetFunc` を呼ぶ。どちらも GUI の操作か状態の復元から呼ばれ、オーディオスレッドからは呼ばれない。

- GUI からの操作のときは、ユーザーがパラメータを操作したのと同じようにホストに知らせる（`Begin`/`Inform`/`EndInformHostOfParamChange`。AU はパラメータ変更のイベントで旧 AU 版と同じ。VST2 は旧版では知らせていなかった）。GUI にも `SendParameterValueFromAPI` で知らせる。
- 状態の復元中（`RestoreScope`）は知らせない。復元のあとはホストが値を読み直すので不要で、オートメーションの記録にもなりうる。

## 確認

`tools/c700state/statecheck.sh check` に `iplug/build/out/C700.component` と `C700.vst` を渡すと、旧版で作った基準データと比べられる（VST3 は未対応）。

## 未確認・未対応

- GUI
- VST3: 各 DAW で MIDI のプログラムチェンジが届くか（Steinberg の validator と、SDK のホスト用クラスで作ったテストでは確認済み）、Cubase での VST2 からの自動置き換え（クラス ID と状態の読み込みは、SDK のホスト用クラスで作ったテストで確認済み）
- カーネルがパラメータを変えたときのホストへの通知は、GUI からの操作で実際に届くか未確認（GUI ができてから確認する）
- 新しい形式で保存したデータは旧版では読めない
- Windows ビルド
