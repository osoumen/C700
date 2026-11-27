#!/usr/bin/env python3
# Logic のプロジェクトファイルから、C700 の保存データ（AU ClassInfo）を .aupreset として取り出す。
#
#   extract_logic.py <出力dir> <プロジェクト...>
#
# プロジェクトには .lso / .logic / .logicx（パッケージ）またはその中のデータファイルを渡せる。
# Logic はプラグインの ClassInfo を XML plist のまま埋め込んでいるので、それを探して取り出す。
# 内容が同じものは1つにまとめる。プロジェクトファイルには書き込まない。
import hashlib
import os
import plistlib
import re
import sys

C700_SUBTYPE = 0x43373030  # 'C700'（旧名 Chip700 も同じ）
C700_MANU = 0x56654D61     # 'VeMa'


def data_files(path):
    if os.path.isfile(path):
        yield path
        return
    for root, dirs, files in os.walk(path):
        dirs.sort()
        for f in sorted(files):
            if f in ("ProjectData", "documentData"):
                yield os.path.join(root, f)


def extract(path):
    data = open(path, "rb").read()
    for m in re.finditer(rb"<\?xml", data):
        end = data.find(b"</plist>", m.start())
        if end < 0:
            continue
        blob = data[m.start():end + len(b"</plist>")]
        try:
            p = plistlib.loads(blob)
        except Exception:
            continue
        if isinstance(p, dict) and p.get("subtype") == C700_SUBTYPE and p.get("manufacturer") == C700_MANU:
            yield blob


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__ or "usage: extract_logic.py <outdir> <project...>")
    outdir = sys.argv[1]
    os.makedirs(outdir, exist_ok=True)
    seen = set()
    for proj in sys.argv[2:]:
        base = re.sub(r"[^\w.-]+", "_", os.path.splitext(os.path.basename(proj.rstrip("/")))[0])
        n = 0
        for f in data_files(proj):
            for blob in extract(f):
                h = hashlib.sha256(blob).hexdigest()
                if h in seen:
                    continue
                seen.add(h)
                out = os.path.join(outdir, f"{base}_{n:02d}.aupreset")
                with open(out, "wb") as fp:
                    fp.write(blob)
                print(f"{out}  <- {f}")
                n += 1
        if n == 0:
            print(f"no C700 state: {proj}", file=sys.stderr)


if __name__ == "__main__":
    main()
