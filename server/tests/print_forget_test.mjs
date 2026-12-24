// node tests/print_forget_test.mjs — what is printed and mustn't stay in the printing system (sdk/printforget.js): looked at a little at a time, one request
// at once, and nothing is lost by a failure or a restart.
import { createForgetter } from '../../sdk/printforget.js';

let bad = 0, n = 0;
const is = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`FAIL ${what}: ${JSON.stringify(got)}, wanted ${JSON.stringify(want)}`); } };
const world = (kept = []) => {
  const w = { kept, asked: [], at: 0, most: 0, now: 0, timers: [], answer: () => ({ gone: false }) };
  w.f = createForgetter({
    ask: async (id) => { w.asked.push(id); w.at++; w.most = Math.max(w.most, w.at); await null; await null; w.at--; const a = w.answer(id); if (a instanceof Error) throw a; return a; },
    load: () => w.kept, save: (l) => { w.kept = l; }, later: (fn, ms) => { w.timers.push([fn, ms]); }, now: () => w.now,
  });
  w.tick = async () => { const t = w.timers.shift(); if (!t) return null; w.now += t[1]; await t[0](); return t[1]; };
  return w;
};
{ // twenty at once: one request at a time, so that printing and cancelling have their places
  const w = world();
  for (let i = 1; i <= 20; i++) w.f.add(i);
  is('kept before anything is asked', w.kept.length, 20);
  await w.tick();
  is('one at a time', w.most, 1); is('each once', w.asked.length, 20); is('and still there', w.kept.length, 20);
  w.answer = (id) => ({ gone: id !== 7 });
  await w.tick();
  is('the ones that ended go', w.kept, [7]);
  w.answer = () => ({ gone: true }); await w.tick();
  is('all', w.kept, []); is('and nobody looks any more', w.timers.length, 0);
}
{ // the printing system doesn't answer: nothing is given up; refused for good: it isn't asked for ever
  const w = world(); const e = new Error('no'); e.code = 'no-cups';
  w.answer = () => e; w.f.add(3); await w.tick(); await w.tick();
  is('it stays', w.kept, [3]); is('and is asked again', w.timers.length, 1);
  e.code = 'forbidden'; await w.tick();
  is('refused', w.kept, []);
}
{ // a long job: less and less often, and after a restart it goes on from what was kept
  const w = world(); w.f.add(9);
  const gaps = []; for (let i = 0; i < 70; i++) gaps.push(await w.tick());
  is('soon at first', gaps[1] <= 15000, true); is('and then not all the time', gaps[69] >= 240000, true); is('kept', w.kept, [9]);
  const z = world(w.kept); z.answer = () => ({ gone: true }); z.f.start(); await z.tick();
  is('the next session', [z.asked, z.kept], [[9], []]);
}
{ const w = world(['x', -1, 4.5, 6, 6]); w.answer = () => ({ gone: true }); w.f.start(); await w.tick(); is('only numbers of jobs, once', w.asked, [6]); }
console.log(bad ? `print-forget-test: ${bad} FAILED` : `print-forget-test: ok (${n} checks)`);
process.exit(bad ? 1 : 0);
