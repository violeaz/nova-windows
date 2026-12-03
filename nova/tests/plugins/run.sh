#!/bin/bash
# 插件校验的对拍：同一批插件文件夹分别用 nova-macos 的 scripts/novaplugin.py 和这里的 include/NovaPlugins.h
# （novaplugin_check.cpp）校验，结果要一样。在 Mac 上跑：
#
#   NOVA_MACOS_DIR=../nova-macos nova/tests/plugins/run.sh
#
# 已知的、只差在文字上的地方（C++ 跟 Swift 版 NovaPlugins.swift 走）先抹平再比：
#   - 文件名不合规：Python 给文件名加引号（{name!r}）。
#   - manifest 看不懂的值：Python 写「看不懂：值」，Swift 写「看不懂 值」（值带前导空格）。
#   - 没给音节表、词条表时的提示。
#   - keymap-nested-bad：下一层看不懂的值（keymap: initials: {zh}），Swift 原样记下不报错，novaplugin.py 报「看不懂」。
#     这是 novaplugin.py 和 Swift 不一致，修好之前（NOVAPLUGIN_PY 指向修过的副本可以验证）先去掉 Python 这一行。
# 每个插件里错误、提示的先后不比（Python 按 manifest 里 files: 的顺序，Swift 按文件名排）。
# 另外：辅助码按 tiger 表生成词库，和 aux_tables.py gen 逐字节比对（NovaAuxGen.cpp）。
set -euo pipefail
cd "$(dirname "$0")/../../.."
MACOS="${NOVA_MACOS_DIR:-../nova-macos}"
AUXDIR="$MACOS/.scratch/wanxiang/aux"
T=$(mktemp -d -t nova-plugins)
trap 'rm -rf "$T"' EXIT

python3 -I -B nova/tests/plugins/make_fixtures.py "$MACOS/plugins" "$AUXDIR/nova_aux_tiger.txt" "$T/fx"
clang++ -std=c++17 -O2 -Wall -Iinclude nova/tests/plugins/novaplugin_check.cpp -o "$T/check"
args=(--quanpin "$MACOS/nova-schema/nova_quanpin.txt" --base "$AUXDIR/nova_wx.base.txt")
python3 -I -B "${NOVAPLUGIN_PY:-$MACOS/scripts/novaplugin.py}" check "$T"/fx/* "${args[@]}" >"$T/py.txt" || true
"$T/check" "$T"/fx/* "${args[@]}" >"$T/cpp.txt" || true

normalize() {
  python3 -I -c '
import re, sys
blocks, cur = [], None
for line in open(sys.argv[1], encoding="utf-8"):
    line = line.rstrip("\n")
    line = re.sub(r"文件名 \x27(.*)\x27 不合规", r"文件名 \1 不合规", line)
    line = re.sub(r"看不懂[：: ]*", "看不懂 ", line)
    line = line.replace("没给音节表（--quanpin），", "没有音节表，").replace("没给词条表（--base），", "没有词条表，")
    if line.startswith(("✓", "✗")):
        cur = [line, []]
        blocks.append(cur)
    elif cur[0].endswith("/keymap-nested-bad（keymap-nested-bad，shuangpin）") and "看不懂" in line:
        cur[0] = "✓" + cur[0][1:]
    else:
        cur[1].append(line)
for head, body in blocks:
    print(head)
    for l in sorted(body):
        print(l)
' "$1"
}
normalize "$T/py.txt" >"$T/py.norm"
normalize "$T/cpp.txt" >"$T/cpp.norm"
if ! diff -u "$T/py.norm" "$T/cpp.norm"; then
  echo "插件校验：Python 和 C++ 不一致"
  exit 1
fi
echo "插件校验：$(grep -c '^[✓✗]' "$T/py.norm") 个插件，Python 和 C++ 一致（$(grep -c '^✓' "$T/py.norm") 个通过）"
[ -n "${NOVA_SHOW:-}" ] && cat "$T/cpp.txt"

# scan()：内置目录 + 用户目录（用户的 flypy 坏了，不盖住内置的；用户的 mspy 改成辅助码类型，不收）。
mkdir -p "$T/user"
cp -R "$T/fx/flypy" "$T/user/flypy"
echo "zz	zou" >>"$T/user/flypy/keys.tsv"
cp -R "$T/fx/aux-good" "$T/user/mspy"
sed -i '' 's/^id: aux-good/id: mspy/' "$T/user/mspy/manifest.yaml"
cp -R "$T/fx/semicolon-ok" "$T/user/semicolon-ok"
"$T/check" --scan "$MACOS/plugins" "$T/user" >"$T/scan.txt"
grep -q '^builtin/flypy shuangpin 小鹤双拼 ok' "$T/scan.txt"
grep -q '^user/flypy shuangpin 小鹤双拼 overrides broken' "$T/scan.txt"
grep -q '^user/mspy aux .* overrides broken' "$T/scan.txt"
grep -q '^user/semicolon-ok shuangpin .* ok' "$T/scan.txt"
[ "$(head -1 "$T/scan.txt" | cut -d' ' -f1)" = builtin/zrm ]
echo "scan：通过"

# install_folder()：装进用户目录（外面多一层文件夹也认），同 id 不同类型的不收，坏的不收、不留半个。
mkdir -p "$T/wrap" "$T/u2"
cp -R "$T/fx/semicolon-ok" "$T/wrap/inner"
"$T/check" --install "$T/wrap" "$MACOS/plugins" "$T/u2" "$MACOS/nova-schema/nova_quanpin.txt" | grep -q '^installed semicolon-ok'
[ -f "$T/u2/semicolon-ok/keys.tsv" ] && [ -f "$T/u2/semicolon-ok/manifest.yaml" ]
! "$T/check" --install "$T/user/mspy" "$MACOS/plugins" "$T/u2" "$MACOS/nova-schema/nova_quanpin.txt" >"$T/inst.txt"
grep -q '同 id，类型却不同' "$T/inst.txt"
! "$T/check" --install "$T/fx/dup-keys" "$MACOS/plugins" "$T/u2" "$MACOS/nova-schema/nova_quanpin.txt" >/dev/null
[ "$(ls -A "$T/u2")" = semicolon-ok ]
echo "install：通过"

# 辅助码词库生成：C++（NovaAuxGen.cpp）和 aux_tables.py gen 逐字节一致。
cat >"$T/gen_main.cpp" <<'EOF'
#include "NovaAuxGen.h"
#include <cstdio>
int main(int argc, char** argv) {
  std::string err;
  bool ok = nova_aux::generate(argv[1], argv[2], argv[3], std::string(argv[4]) + "/nova_wx.dict.yaml",
                               std::string(argv[4]) + "/nova_wx_jp.dict.yaml", [](double) {}, &err);
  if (!ok) std::fprintf(stderr, "failed: %s\n", err.c_str());
  return ok ? 0 : 1;
}
EOF
clang++ -std=c++17 -O2 -IWeaselDeployer WeaselDeployer/NovaAuxGen.cpp "$T/gen_main.cpp" -o "$T/gen"
for scheme in tiger:虎码 flypy:小鹤; do
  id=${scheme%%:*}
  label=${scheme#*:}
  mkdir -p "$T/gen-$id/py" "$T/gen-$id/cpp"
  python3 -I -B "$MACOS/scripts/wanxiang/aux_tables.py" gen "$AUXDIR/nova_wx.base.txt" "$AUXDIR/nova_aux_${id}.txt" \
    "$T/gen-$id/py" "$label"
  "$T/gen" "$AUXDIR/nova_wx.base.txt" "$AUXDIR/nova_aux_${id}.txt" "$label" "$T/gen-$id/cpp"
  cmp "$T/gen-$id/py/nova_wx.dict.yaml" "$T/gen-$id/cpp/nova_wx.dict.yaml"
  cmp "$T/gen-$id/py/nova_wx_jp.dict.yaml" "$T/gen-$id/cpp/nova_wx_jp.dict.yaml"
  echo "词库生成（${label}）：和 aux_tables.py 逐字节一致"
done
