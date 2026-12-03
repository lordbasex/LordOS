// alma_hands_driver.mjs — runs Alma's real tool loop (sdk/almahandsmodel.js runAlmaHands) for tests/hands_e2e.py 19, with
// everything outside it asked of the parent over stdio, one JSON object per line: the model's next answer (a scripted
// fake model: no real one), each Hands call (the parent sends it to build/lordos-mcp --headless as it is), and the
// person's yes or no to an act. The loop itself is not the test's: its parsing, its bounds, "asked first" and Stop are
// the product's code.
//
//   node tests/alma_hands_driver.mjs '{"order":"…","level":"approve","maxSteps":4}'
//   → {"ask":"model","messages":[…]}      ← {"text":"…"}            (any reply may carry "stop":true: the panel's Stop)
//   → {"ask":"call","call":{name,arguments}}  ← {"result":{…MCP result…}}
//   → {"ask":"confirm","line":{…}}         ← {"yes":true|false}
//   → {"step":{…}}                         (what Alma's panel would show; no reply)
//   → {"end":{end,steps,answer}}
import { createInterface } from 'node:readline';
import { runAlmaHands } from '../../sdk/almahandsmodel.js';

const opts = JSON.parse(process.argv[2] || '{}');
const rl = createInterface({ input: process.stdin });
const waiting = [];
const lines = [];
rl.on('line', (l) => { const w = waiting.shift(); if (w) w(l); else lines.push(l); });
const next = () => new Promise((res) => { if (lines.length) res(lines.shift()); else waiting.push(res); });
const say = (o) => process.stdout.write(`${JSON.stringify(o)}\n`);
let stop = false;
const ask = async (o) => { say(o); const r = JSON.parse(await next()); if (r.stop === true) stop = true; return r; };

const r = await runAlmaHands({
  order: opts.order, level: opts.level, maxSteps: opts.maxSteps, nonce: 'e2e',
  model: async (messages) => (await ask({ ask: 'model', messages })).text,
  call: async (call) => (await ask({ ask: 'call', call })).result,
  confirm: opts.noConfirm ? undefined : async (line) => (await ask({ ask: 'confirm', line })).yes,
  stopped: () => stop,
  onStep: (step) => say({ step }),
});
say({ end: r });
rl.close();
