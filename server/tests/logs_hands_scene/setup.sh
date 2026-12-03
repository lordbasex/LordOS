#!/bin/sh
# setup.sh HOME — the scene's records (tests/app_scene_headless.sh logs_hands_scene; docs/HANDS.md "The audit trail"):
# 6000 made-up records of today in the audit trail's files as lord-server writes them (4000 looks, 2000 actions with
# refusals, errors, an approval, stated reasons and one typed text), one control record and two lines of the old
# actions.log. Nothing real: every name is invented here.
H=${1:?usage: setup.sh HOME}
D="$H/.local/state/lordos/hands"
mkdir -p "$D" || exit 1
chmod 700 "$D"
node -e '
const fs = require("fs"), dir = process.argv[1];
const now = Date.now(), t0 = now - 3 * 3600e3;
const head = (seq, t) => `{"v":1,"seq":${seq},"t":${t},"ts":"${new Date(t).toISOString()}","session":"s5ce9e0000001",`;
const apps = ["notes", "files", "mail", "terminal", "calculator"];
const acts = [], reads = [];
let seq = 0;
acts.push(head(++seq, t0) + `"type":"person","agent":"person","what":"on"}`);
acts.push(head(++seq, t0 + 5) + `"type":"connect","conn":1,"agent":"claude","agent_name":"Claude Code","level":"approve","what":"token","detail":"program=lordos-mcp parent=claude tty=pts/3"}`);
for (let i = 0; i < 6000; i++) {
  const t = t0 + 10 + i * 1500, app = apps[i % 5], win = `${app}#${i % 2}`;
  const who = `"conn":1,"agent":"claude","agent_name":"Claude Code","level":"approve"`;
  const place = `"win":"${win}","app":"${app}","win_kind":"native","title":"Made-up window ${i % 7}"`;
  if (i % 3) { reads.push(head(++seq, t) + `"type":"call",${who},"call":"${i % 2 ? "read" : "screenshot"}","risk":"read",${place},"result":"ok","ms":${i % 40}}`); continue; }
  let rest;
  if (i % 300 === 0) rest = `"call":"type","risk":"danger","mode":"human",${place},"role":"terminal","flags":["terminal"],"approval":"no","result":"refused","refusal":"approval","refusal_kind":"approval","ms":60000,"why":"run the build to see the error","input":{"kind":"text","len":11}`;
  else if (i % 75 === 0) rest = `"call":"pointer","action":"left_click","risk":"write","mode":"human",${place},"role":"button","name":"Delete everything","ref":"ref_${i % 90}","box":[100,200,120,28],"x":160,"y":214,"result":"refused","refusal":"policy","refusal_kind":"policy","ms":2`;
  else if (i % 51 === 0) rest = `"call":"set-value","risk":"write","mode":"machine",${place},"ref":"ref_${i % 90}","result":"not-found","refusal_kind":"not-found","ms":1,"input":{"kind":"value","len":4}`;
  else if (i % 9 === 0) rest = `"call":"type","risk":"write","mode":"human",${place},"role":"textarea","name":"Note text","result":"ok","ms":${900 + i % 500},"why":"write the shopping list","input":{"kind":"text","len":12,"text":"milk, bread\\n"}`;
  else rest = `"call":"pointer","action":"left_click","risk":"write","mode":"human",${place},"role":"button","name":"Made-up button ${i % 23}","ref":"ref_${i % 90}","box":[${100 + i % 300},${150 + i % 200},96,28],"x":${148 + i % 300},"y":${164 + i % 200},"result":"ok","ms":${120 + i % 300},"ev":[${i},${i + 2}],"why":"step ${i} of the made-up task"`;
  acts.push(head(++seq, t) + `"type":"call",${who},${rest}}`);
}
fs.writeFileSync(dir + "/audit.jsonl", acts.join("\n") + "\n", { mode: 0o600 });
fs.writeFileSync(dir + "/audit-reads.jsonl", reads.join("\n") + "\n", { mode: 0o600 });
fs.writeFileSync(dir + "/audit-control.jsonl", head(++seq, now - 60000) + `"type":"trail","agent":"person","what":"record-input","detail":"on"}\n`, { mode: 0o600 });
const d = new Date(now - 4 * 3600e3).toISOString().slice(0, 19) + "Z";
fs.writeFileSync(dir + "/actions.log", `${d} person hands on\n${d} claude approve pointer left_click write app=notes button "Old button" ok\n`, { mode: 0o600 });
' "$D"
