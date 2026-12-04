# C700 iPlug2 版

旧版（VSTGUI 3 + AU SDK / VST2 SDK）から iPlug2 へ移行した版。エンジン（`C700Kernel` 以下）は旧版と同じソースを使い、ここにはホストとのやりとりと GUI（IGraphics）を置く。
旧版のビルド（`C700.xcodeproj`、`vc2015/`、旧ラッパーと旧 GUI のソース、`vstgui/`・`CoreAudio/`・`libpng/`・`zlib/`）は削除した。必要なときは、削除前のコミットから取り出す（`git log -- C700.xcodeproj` で探せる）。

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

成果物は `iplug/build/out/` に出る。iPlug2 の既定ではビルドのたびに `~/Library/Audio/Plug-Ins/` へコピーされ、インストール済みの C700 を上書きするので、`CMakeLists.txt` で無効にしてある。DAW で試すときだけ `-DIPLUG_DEPLOY_PLUGINS=ON` を付ける。`graphics/` に画像を足したときは、`cmake -S iplug -B iplug/build` で設定を読み直してからビルドする（画像の一覧はそのときに作られる）。画像を差し替えただけなら、そのままビルドすればよい（リンクを同梱した画像に依存させてあるので、画像のコピー → リンク → `~/Library/Audio/Plug-Ins/` へのコピー の順に行われる）。

`setup.sh` は、サブモジュール（`deps/iPlug2`、`deps/vst3sdk`）を取得し、iPlug2 にパッチ（下記）を当て、iPlug2 が SDK を探す場所（`deps/iPlug2/Dependencies/IPlug/VST3_SDK`、`VST2_SDK`）に SDK へのリンクを作る。VST2 SDK はリポジトリ内の `vstsdk2.4` を使う。

## iPlug2 へのパッチ

`patches/iPlug2-*.patch` を `setup.sh` が iPlug2 に当てる（当て済みなら何もしない）。サブモジュールが記録するのは iPlug2 のコミットだけで、パッチを当てた作業ツリーの変更は `.gitmodules` の `ignore = dirty` で無視する。iPlug2 を更新するときは、パッチが当たるか確かめる。

- `iPlug2-au-user-preset-name.patch`: AU で、ホストがユーザープリセット（`kAudioUnitProperty_PresentPreset` の番号が負）として設定した名前と、ClassInfo の `name` を保ち、`PresentPreset` と ClassInfo で返す（AUBase と同じ動き）。iPlug2 の元の実装は名前を捨てていて、`auval` が "Preset name is not retained in retrieved class data" と警告していた。`C700Plugin::GetState` / `SetState` は、これが追加する `HasAUUserPreset` / `GetAUUserPresetName` / `SetAUUserPresetName` を使う。iPlug2 本家にプルリクエストするかは未定。

パッチを作り直すときは、`deps/iPlug2` で変更してから `git -C iplug/deps/iPlug2 diff > iplug/patches/<名前>.patch`。

## Windows でのビルド

VST2（Cubase、Reaper）と VST3 の動作を確認済み（64 ビット版）。

Visual Studio 2022 と CMake、Git が要る。64 ビット版だけを作る（32 ビット版は作らない）。PowerShell で:

```
powershell -ExecutionPolicy Bypass -File iplug\setup.ps1
cmake -S iplug -B iplug\build-win -G "Visual Studio 17 2022" -A x64
cmake --build iplug\build-win --config Release
```

- `setup.ps1` は `setup.sh` と同じことをする。SDK へのリンクは、管理者権限の要らないディレクトリのジャンクションで作る。
- エンジンの Windows 用の部分は旧 vc2015 のプロジェクトと同じ: ピッチ検出は `noveclib/czt.cpp`・`fft.cpp`、旧プレフィックスヘッダが補っていた `windows.h` とエンディアン変換のマクロは `engine_prefix.h`、USB と波形ファイルのために `setupapi`・`winusb`・`winmm` をリンクする。
- 画像は `resources/main.rc` でモジュールに埋め込む（`graphics/` の画像を足したら、ここにも足す）。
- フォント: Monaco は Windows に無いので、デザインと字の大きさが近い Lucida Console、Courier は Courier New を使う（`C700UI.cpp` の `SubstituteFamily`）。文字の大きさの補正は、TrueType の hhea・head の値から求める。NanoVG は ascender〜descender の中央で上下を揃えるので、Windows では字（「0」）の上端との差から縦位置の補正も求める（`C700Controls.h` の `TextRect`）。
- ソースの文字コード: MSVC は BOM の無いファイルを Shift_JIS として読むので、日本語のコメントがある UTF-8 のファイルには BOM を付ける（付けないと、コメントの最後の字が改行を巻き込んで次の行が消えることがある）。

## ファイル

- `C700Plugin.cpp/h`: パラメータ、MIDI、音声出力。旧 VST2 版（削除した `C700VST.cpp`）と同じ割り当て。
- `C700State.cpp`: 保存と復元。新しい形式と、旧 AU 版・旧 VST2 版の形式を読む。
- `C700VST3.cpp`: VST3 での MIDI チャンネルごとのプログラムチェンジ（下記）。
- `engine_prefix.h`、`compat/vstgui.h`: 旧ビルドのプレフィックスヘッダ（`vstgui.h` 経由）が補っていたマクロとヘッダの代わり。
- 旧 AU 版と同じく、AU 版だけエンジンを `AU=1` でコンパイルする（旧 ClassInfo の辞書を読むため）。
- `C700UI.cpp`: GUI の組み立て。旧 GUI と同じ表（`ControlInstacnesDefs.h` の `sCntl[]`、`RecordingViewCntls.h` の `sRecordingViewCntls[]`）から部品を作る（部品の絵は `C700Art.cpp`）。録音設定の画面とヘルプの画面は、部品のグループとして作って出し入れする。
- `C700Art.h` / `C700Art.cpp`: 部品の絵。旧 GUI の部品の画像（ノブ、スライダーのつまみ、チェックボックス、上下の矢印、トラック番号、バンク、画像の押しボタン、Velocity Curve など）と同じ形と色を、コードで描く（高解像度の画面でも鮮明にするため）。置き換えていない画像は、画像をそのまま描く。
- `C700Controls.h`: GUI の部品。旧 GUI の自作部品（`MyKnob`、`MySlider`、`MyParamDisplay`、`MyTextEdit`、`WaveView` など）と同じ見た目と操作。部品はパラメータ（iPlug2 のパラメータ）にもプロパティ（`PropertyBound`）にもつなげる。
- `C700UIHost.h`: GUI からエンジンを使うためのインターフェース（旧 GUI の `EfxAccess` の代わり）。`C700Plugin` が実装する。UI スレッドからカーネルを直接呼ぶ。カーネル側の変化は、部品が描画のたびに値を読み直して反映する。
- `C700FileOps.cpp/h`: 音色の読み込み・書き出しと、波形からの自動計算。旧 GUI の `C700GUI` から移した処理。

## GUI

- 画面の大きさ、部品の位置、見た目は旧 GUI と同じ。部品の画像は `C700Art.cpp` がコードで描き、背景（`AUBackground.png`）、ヘルプ（`help.png`）、プレイヤーコードの案内（`firstopen.png`）だけ画像を使う。背景とヘルプは、高解像度の画面では 2 倍の画像（`AUBackground@2x.png`、`help@2x.png`。iPlug2 が名前で自動的に選び、画面の倍率が変わると読み直す）を使う。プレイヤーコードの案内は拡大して描く。1 倍の背景の画像は左上に「C700」のロゴが入っているので、右隣の無地の部分で覆ってから文字（Arial Black）として描き直す（`C700UI.cpp` の `C700Background`。2 倍の画像にはロゴが無い）。表の ID で、部品のつなぎ先（パラメータ、プロパティ、コマンド）が決まる。
- フォントはシステムのものを名前で読み込む（Arial、Monaco など）。IGraphics の NanoVG の描画は文字の大きさを「アセンダからディセンダまでの高さ」として扱うので、旧 GUI（CoreText のポイント）と同じ大きさになるよう、フォントごとに比率を掛けている（`C700UI.cpp` の `Text()`）。
- iPlug2 は macOS で、`config.h` の `BUNDLE_DOMAIN.BUNDLE_MFR.<形式>.BUNDLE_NAME` のバンドル ID で自分のバンドルを探して画像を読む。`resources/*-Info.plist` の `CFBundleIdentifier` と一致させること。
- 旧 GUI でも無効だった XMSNES 用の文字列と、その Copy ボタンの動作は作っていない。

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

- GUI からの操作のときは、ユーザーがパラメータを操作したのと同じようにホストに知らせる（`Begin`/`Inform`/`EndInformHostOfParamChange`。AU はパラメータ変更のイベントで旧 AU 版と同じ。VST2 は旧版では知らせていなかった）。知らせ方は GUI の部品を操作したときと同じ `SendParameterValueFromUI`（VST3 では、ホストが読むコントローラ側の値もこれで更新される）。GUI には `SendParameterValueFromDelegate` で直接知らせる（`SendParameterValueFromAPI` のキューは VST3 版では iPlug2 が取り出さない）。
- 状態の復元中（`RestoreScope`）は知らせない。復元のあとはホストが値を読み直すので不要で、オートメーションの記録にもなりうる。

## 確認

`tools/c700state/statecheck.sh check` に `iplug/build/out/C700.component` と `C700.vst` を渡すと、旧版で作った基準データと比べられる（VST3 は未対応）。

## 未確認・未対応

- 新しい形式で保存したデータは旧版では読めない
