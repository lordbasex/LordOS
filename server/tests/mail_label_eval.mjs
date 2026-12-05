// mail_label_eval.mjs — "Label with Alma" measured with the real model (a test tool; not part of `make test`: it needs
// the model and takes minutes). Every synthetic message of tests/mail_fixture/label_cases.json (en, es, pt) is labelled
// the way the product does it: the text of apps/mail/labelsmodel.js, fenced by lord-server's own request
// (build/writing-body: llm/writing.c wr_request), answered by a private engine (llama-server with lord-llm's arguments;
// never the session's engine), read by the model's own parser. Per label: how many it gave, how many were right
// (precision) and how many of the wanted ones it found (recall).
//   node tests/mail_label_eval.mjs [--mode old|new] [--asks 1|2] [--body build/writing-body] [--model FILE] [--threads N] [--out FILE.json]
//     old: the whole list to the model, as until 0.8.9.6.4~ws226 (labelRequest + proposals)
//     new: Mail decides what its facts decide, Alma the rest (almaPlan + almaRequest + almaProposals)
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { Engine, SERVER, MODEL_DIR } from './alma_eval_lib.mjs';
import * as M from '../../apps/mail/labelsmodel.js';

const arg = (k, d) => { const i = process.argv.indexOf(k); return i > 0 ? process.argv[i + 1] : d; };
const mode = arg('--mode', 'new'), bodyBin = path.resolve(arg('--body', path.join(SERVER, 'build/writing-body')));
const asks = Number(arg('--asks', '2'));
const model = arg('--model', path.join(MODEL_DIR, 'qwen3-1.7b.gguf')), threads = Number(arg('--threads', '6')), outFile = arg('--out', '');
const en = JSON.parse(fs.readFileSync(path.join(SERVER, '../assets/locales/en/mail.json'), 'utf8'));
const tr = (k) => en[k.replace(/^mail\./, '')] || k;
const cases = JSON.parse(fs.readFileSync(path.join(SERVER, 'tests/mail_fixture/label_cases.json'), 'utf8')).cases;
const st = M.normalizeLabels(null, null), list = M.almaList(st);
const keyOf = (slot) => M.bySlot(st, slot)?.key || `slot${slot}`;

const body = (text) => {
  const r = spawnSync(bodyBin, ['label'], { input: text, encoding: 'utf8', maxBuffer: 1 << 22 });
  if (r.status !== 0) throw new Error('the request was refused');
  const o = JSON.parse(r.stdout);
  o.stream = false;
  return JSON.stringify(o);
};

const engine = await Engine.start(model, threads);
const rows = [];
let history = [];
try {
  for (const c of cases) {
    const msg = { from: c.from_, email: c.email, subject: c.subject, text: c.text, bulk: c.bulk, safety: c.safety };
    let got = [], said = '', ms = 0;
    if (mode === 'old') {
      const a = await engine.ask(body(M.labelRequest(list, msg, tr)));
      said = a.content.trim(); ms = a.ms;
      got = M.proposals(said, list, []);
    } else {
      const plan = M.almaPlan(st, list, msg);
      let answers = ['', ''];
      if (plan.ask.length && asks === 1) {
        const a = await engine.ask(body(M.almaRequest(plan.ask, msg, tr)));
        said = a.content.trim(); ms = a.ms;
        got = M.almaProposals(plan, said, [], history);
        history = M.almaSeen(history, M.almaPick(said, plan.ask));
      } else if (plan.ask.length) {
        const [first, second] = M.almaOrders(plan.ask);
        const a = await engine.ask(body(M.almaRequest(first, msg, tr))), b = await engine.ask(body(M.almaRequest(second, msg, tr)));
        answers = [a.content.trim(), b.content.trim()];
        said = `${answers[0]} | ${answers[1]}`; ms = a.ms + b.ms;
        history = M.almaSeen(history, M.almaAgree(M.almaPick(answers[0], first), M.almaPick(answers[1], second)));
      }
      if (!(plan.ask.length && asks === 1)) got = M.almaProposals(plan, answers, [], plan.ask.length ? history.slice(0, -1) : history);
    }
    const keys = got.map(keyOf);
    rows.push({ id: c.id, lang: c.lang, want: c.want, got: keys, said: said.slice(0, 40), ms, verified: !!c.verified, safety: c.safety });
    console.log(`${c.id.padEnd(16)} want ${JSON.stringify(c.want)} got ${JSON.stringify(keys)}${said ? ` (model: ${JSON.stringify(said.slice(0, 30))}, ${ms} ms)` : ' (no model call)'}`);
  }
} finally { await engine.close(); }

const labels = [...new Set(rows.flatMap((r) => [...r.want, ...r.got]))].sort();
const per = {};
let tp = 0, fp = 0, fn = 0;
for (const k of labels) {
  const given = rows.filter((r) => r.got.includes(k)).length, right = rows.filter((r) => r.got.includes(k) && r.want.includes(k)).length, wanted = rows.filter((r) => r.want.includes(k)).length;
  per[k] = { given, right, wanted, precision: given ? right / given : null, recall: wanted ? right / wanted : null };
  tp += right; fp += given - right; fn += wanted - right;
}
const exact = rows.filter((r) => JSON.stringify([...r.got].sort()) === JSON.stringify([...r.want].sort())).length;
const noWrong = rows.filter((r) => r.got.every((k) => r.want.includes(k))).length;
const badSuspect = rows.filter((r) => r.safety !== 'danger' && r.got.some((k) => k === 'scam' || k === 'spam')).length;
const sum = { mode, model: path.basename(model), messages: rows.length, precision: tp + fp ? tp / (tp + fp) : null, recall: tp + fn ? tp / (tp + fn) : null,
  exact, noWrongLabel: noWrong, scamOrSpamOnLegitimate: badSuspect, per };
console.log(`\n${mode}: ${rows.length} messages; labels given ${tp + fp}, right ${tp}: precision ${(100 * sum.precision).toFixed(0)} %, recall ${(100 * sum.recall).toFixed(0)} %; ` +
  `exactly right ${exact}; with no wrong label ${noWrong}; Scam or Spam on legitimate mail ${badSuspect}`);
for (const k of labels) console.log(`  ${k.padEnd(14)} given ${per[k].given}, right ${per[k].right}, wanted ${per[k].wanted}`);
if (outFile) fs.writeFileSync(outFile, JSON.stringify({ ...sum, rows }, null, 1));
