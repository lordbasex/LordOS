#!/bin/sh
# setup.sh HOME — the scene's file (tests/app_scene_headless.sh editor_wrap_scene, GitHub #264): a JavaScript file of
# 10 000 lines, some of them much longer than the window (a comment, a string, a tab-indented line, Arabic and CJK).
H=${1:?usage: setup.sh HOME}
mkdir -p "$H/Documents" || exit 1
node -e '
const L = [];
for (let i = 0; i < 10000; i++) {
  if (i % 10 === 0) L.push(`// ${i}: a long comment that explains what the next lines do, written as one line that is much wider than the window so it has to wrap at a space`);
  else if (i % 10 === 3) L.push(`\tconst message${i} = "a long string literal with several words in it, also wider than the window, that wraps inside the quotes";`);
  else if (i % 10 === 6) L.push(`const label${i} = "مرحبا بالعالم هذا سطر طويل باللغة العربية يلتف عند عرض النافذة" + "中文字符测试的长行也要在窗口宽度处换行显示";`);
  else L.push(`const value${i} = compute(${i});`);
}
require("fs").writeFileSync(process.argv[1], L.join("\n") + "\n");
' "$H/Documents/long.js"
