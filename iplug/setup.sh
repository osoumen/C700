#!/bin/bash
# iPlug2 版のビルドの準備:
#   - サブモジュール（iPlug2、VST3 SDK）を取得する
#   - iPlug2 にパッチ（patches/iPlug2-*.patch）を当てる
#   - iPlug2 が SDK を探す場所（deps/iPlug2/Dependencies/IPlug）に、SDK へのリンクを作る
#     VST3 SDK は deps/vst3sdk、VST2 SDK はリポジトリ内の vstsdk2.4 を使う
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

git -C "$ROOT" submodule update --init iplug/deps/iPlug2 iplug/deps/vst3sdk
git -C "$HERE/deps/vst3sdk" submodule update --init pluginterfaces base public.sdk cmake

# iPlug2 へのパッチ（patches/*.patch）を当てる。当て済みなら何もしない
# for p in "$HERE"/patches/iPlug2-*.patch; do
#     [ -e "$p" ] || continue
#     if git -C "$HERE/deps/iPlug2" apply --reverse --check "$p" 2>/dev/null; then
#         echo "already applied: $(basename "$p")"
#     else
#         git -C "$HERE/deps/iPlug2" apply "$p"
#         echo "applied: $(basename "$p")"
#     fi
# done

# VST3_SDK と VST2_SDK のフォルダは iPlug2 にあり（README だけが入っている）、その中に SDK の各フォルダへのリンクを作る
DEPS="$HERE/deps/iPlug2/Dependencies/IPlug"
for d in base pluginterfaces public.sdk; do
    ln -sfn "../../../../vst3sdk/$d" "$DEPS/VST3_SDK/$d"
done
# vstsdk2.4 がなければ VST2 は飛ばす（AU と VST3 だけビルドする）
if [ -d "$ROOT/vstsdk2.4/pluginterfaces/vst2.x" ]; then
    for d in pluginterfaces public.sdk; do
        ln -sfn "../../../../../../vstsdk2.4/$d" "$DEPS/VST2_SDK/$d"
    done
    ls "$DEPS/VST2_SDK/pluginterfaces/vst2.x/aeffectx.h" > /dev/null
else
    echo "vstsdk2.4 not found: skipping VST2 (AU and VST3 only)"
fi
ls "$DEPS/VST3_SDK/pluginterfaces/vst/ivstaudioprocessor.h" > /dev/null
echo "ready"
