#!/bin/bash
# 保存データ互換性チェック
#
#   statecheck.sh make  <出力dir>   <C700.component|-> <C700.vst|-> [入力dir...]
#   statecheck.sh check <基準dir>   <C700.component|-> <C700.vst|-> [入力dir...]
#
# 入力dir 内の *.aupreset / *.fxb / *.fxp それぞれについて
#   raw/<名前>.txt        ファイルをそのままデコードしたもの
#   roundtrip/<名前>.txt  プラグインに読み込ませて保存し直したものをデコードしたもの
# を作る。check は同じものを一時dirに作り、基準dirと比べる（'#' で始まる行は比較しない）。
# プラグインに "-" を渡すと、その形式の round-trip を省略する。
# 入力dir を省略すると dist/macosx/Demo Song を使う。

set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
TOOL="$HERE/build/c700state"

usage() { sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
[ $# -ge 4 ] || usage
MODE="$1"; DEST="$2"; AU="$3"; VST="$4"; shift 4
[ "$MODE" = make ] || [ "$MODE" = check ] || usage
[ $# -gt 0 ] || set -- "$ROOT/dist/macosx/Demo Song"

make -s -C "$HERE" || exit 1

if [ "$MODE" = check ]; then
    GOLDEN="$DEST"
    OUT="$(mktemp -d "${TMPDIR:-/tmp}/c700state.XXXXXX")"
else
    OUT="$DEST"
fi
mkdir -p "$OUT/raw" "$OUT/roundtrip"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/c700state-work.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

fail=0
for corpus in "$@"; do
    while IFS= read -r -d '' f; do
        rel="${f#"$corpus"/}"
        name="$(printf '%s' "$rel" | tr '/ ' '__')"
        ext="${f##*.}"
        "$TOOL" dump "$f" > "$OUT/raw/$name.txt" || { echo "FAILED dump: $rel"; fail=1; continue; }
        case "$ext" in
            aupreset) plugin="$AU";  cmd=au-roundtrip ;;
            *)        plugin="$VST"; cmd=vst-roundtrip ;;
        esac
        [ "$plugin" = - ] && continue
        tmp="$WORK/rt.$ext"
        if "$TOOL" "$cmd" "$plugin" "$f" "$tmp"; then
            "$TOOL" dump "$tmp" > "$OUT/roundtrip/$name.txt"
        else
            echo "FAILED $cmd: $rel"; fail=1
        fi
    done < <(find "$corpus" \( -name '*.aupreset' -o -name '*.fxb' -o -name '*.fxp' \) -print0 | sort -z)
done

if [ "$MODE" = make ]; then
    echo "wrote $(find "$OUT" -name '*.txt' | wc -l | tr -d ' ') dumps to $OUT"
    exit $fail
fi

# check: '#' 行を除いて比較
strip() { grep -v '^#' "$1" > "$2" || true; }
for g in "$GOLDEN"/raw/*.txt "$GOLDEN"/roundtrip/*.txt; do
    [ -f "$g" ] || continue
    r="$OUT/${g#"$GOLDEN"/}"
    label="${g#"$GOLDEN"/}"
    if [ ! -f "$r" ]; then
        # round-trip を省略した形式は比較しない
        case "$label" in
            roundtrip/*.aupreset.txt) [ "$AU" = - ] && continue ;;
            roundtrip/*) [ "$VST" = - ] && continue ;;
        esac
        echo "MISSING $label"; fail=1; continue
    fi
    strip "$g" "$WORK/a"; strip "$r" "$WORK/b"
    if ! diff -u "$WORK/a" "$WORK/b" > "$WORK/d"; then
        echo "DIFF $label"; sed 's/^/    /' "$WORK/d" | head -40; fail=1
    fi
done
for r in "$OUT"/raw/*.txt "$OUT"/roundtrip/*.txt; do
    [ -f "$r" ] || continue
    [ -f "$GOLDEN/${r#"$OUT"/}" ] || { echo "NEW ${r#"$OUT"/} (not in golden)"; fail=1; }
done
rm -rf "$OUT"
[ $fail = 0 ] && echo "OK: matches $GOLDEN"
exit $fail
