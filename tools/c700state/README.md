# c700state — 保存データ互換性チェック

C700 の保存データ（AU の ClassInfo / `.aupreset`、VST2 の `.fxb` / `.fxp`）を、比較用の正規化テキストに書き出すツール。
フレームワーク移行などで保存形式や復元処理を変えたときに、旧バージョンのデータが同じ状態として読み込まれるかを確認するために使う。

## しくみ

- `dump`: ファイルをそのままデコードする。プロパティの型と保存キーは `C700Properties.cpp` の表を使う。
- `au-roundtrip` / `vst-roundtrip`: ビルド済みのプラグインを実際にロードし、状態を復元させてから保存し直す。旧データ向けの補正（`sr` → `sr2` の移行、未保存項目への初期値など）も結果に含まれる。
- 出力は1行1項目で、並び順は固定。`param.NN`（実値）、`song.<保存キー>`、`pgNNN.<保存キー>`、`note:`（不明なキーやチャンク）の順に並ぶ。BRR などの可変長データは長さと SHA-256 で表す。`#` で始まる行はヘッダ情報で、比較には使わない。

## 使い方

```bash
make -C tools/c700state
```

```bash
tools/c700state/build/c700state dump "dist/macosx/Demo Song/gtme/gtme.aupreset"
```

基準データ（`tests/state-golden/`）を作る、または現在のビルドと比べる:

```bash
tools/c700state/statecheck.sh make  tests/state-golden <C700.component> <C700.vst>
```

```bash
tools/c700state/statecheck.sh check tests/state-golden <C700.component> <C700.vst>
```

- 入力ディレクトリを省略すると `dist/macosx/Demo Song` を使う。後ろに複数のディレクトリを並べると、それらをまとめて対象にする。
- プラグインの代わりに `-` を渡すと、その形式の round-trip を省略する。
- `vst-roundtrip` は、環境変数 `C700STATE_TRACE` があると、プラグインからホストへのパラメータ変更の通知（`audioMasterAutomate` など）の回数を表示する。状態の復元中に通知していないことの確認に使う。
- 基準データは、作成時点の `C700Properties.cpp` の表でデコードしている。表に項目を追加したら基準データを作り直す。

## Logic のプロジェクトから元のデータを取り出す

Logic でプロジェクトを開いて aupreset を書き出すと、インストール済みの C700 で一度 round-trip したデータになり、旧データ向けの補正が済んでしまう。元のデータを確かめたいときは、プロジェクトファイルから直接取り出す:

```bash
tools/c700state/extract_logic.py <出力dir> <プロジェクト.lso|.logic|.logicx ...>
```

- Logic はプラグインの ClassInfo を XML plist のまま埋め込んでいる。古い `.lso`、`.logic` パッケージの `LgDoc/documentData`、`.logicx` の `ProjectData`（`Project File Backups` も含む）のどれからでも取り出せる。
- 内容が同じものは1つにまとめる。プロジェクトファイルには書き込まない。
- 取り出したディレクトリを `statecheck.sh` の入力ディレクトリに指定する。
- 取り出したデータにはサンプル、曲名、ファイルパスが含まれる。取り出したデータも、それから作った基準データも、リポジトリには入れず手元に置く:

  ```bash
  tools/c700state/statecheck.sh make  <手元dir>/golden <C700.component> <C700.vst> <手元dir>/logic
  ```

  ```bash
  tools/c700state/statecheck.sh check <手元dir>/golden <C700.component> <C700.vst> <手元dir>/logic
  ```

## 注意

- Apple Silicon では署名のないプラグインは読み込めない。`dist/macosx` のバイナリは未署名なので、コピーしてアドホック署名してから使う（`codesign -f -s - <コピー>`）。
- AU の round-trip は `AudioComponentRegister` を使うので、Claude Code のサンドボックス内では失敗する。サンドボックスの外で実行する。
- プラグインのビルド例（`tools/c700state/build/` に出力する）:

  ```bash
  xcodebuild -project C700.xcodeproj -scheme "C700 AU" -configuration Deployment -derivedDataPath tools/c700state/build/dd DEPLOYMENT_LOCATION=NO build
  ```

  Deployment ビルドは、スクリプトフェーズで成果物を `dist/macosx/` にコピーし、配布用バイナリを上書きする。リリース目的でなければ、ビルド後に元に戻す:

  ```bash
  git checkout -- dist/macosx/C700.component dist/macosx/C700.vst
  ```
