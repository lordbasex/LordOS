// A search field whose list is drawn later (sdk/textfieldmodel.js deferInit/deferTyped/deferProp; SearchField's defer,
// S-2 2026-12-13): typed 16+ characters 30 ms apart while the app's value comes back late, in bursts or not at all, the
// field keeps every character; a value from outside still replaces it. node server/tests/textfield_defer_test.mjs
import { deferInit, deferTyped, deferProp } from '../../sdk/textfieldmodel.js';

let ok = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) { console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); process.exitCode = 1; } else ok++; };

// a clock in ms: keys every 30 ms; the app's transition commits `lag` ms after a key, and a new key drops a pending
// commit (React restarts an interrupted transition with the newest value); the field renders after every key and commit
function typeAt(word, { gap = 30, lag, start = '' }) {
  let s = deferInit(start), prop = start, t = 0, pending = null;
  const shown = [];
  const render = () => { s = deferProp(s, prop); shown.push(s.text); };
  for (const ch of word) {
    if (pending && pending.at <= t) { prop = pending.v; pending = null; render(); }
    s = deferTyped(s, s.text + ch);
    render();
    pending = { v: s.text, at: t + lag };
    t += gap;
  }
  if (pending) { prop = pending.v; render(); }
  return { s, prop, shown };
}
const id = 'org.videolan.vlc';                 // QA's: 16 characters
for (const lag of [0, 5, 29, 31, 45, 60, 100, 1000, 5000]) {
  const r = typeAt(id, { lag });
  eq(`16 at 30 ms, lag ${lag}: the field has them all`, r.s.text, id);
  eq(`16 at 30 ms, lag ${lag}: the app ends with them all`, r.prop, id);
  eq(`16 at 30 ms, lag ${lag}: never a character lost on the way`, r.shown.every((x, i, a) => i === 0 || x.length >= a[i - 1].length), true);
}
const long = 'org.videolan.vlc.org.videolan.vlc.org.videolan';   // the e2e's 46
eq('46 at 30 ms, lag 700', typeAt(long, { lag: 700 }).s.text, long);
eq('46 at 20 ms, lag 2700 (a redraw of seconds)', typeAt(long, { gap: 20, lag: 2700 }).s.text, long);

// commits that arrive one by one, each a step behind (every intermediate value): the text stays ahead, then settles
let s = deferInit('');
for (const ch of 'abcdefghijklmnopq') s = deferTyped(s, s.text + ch);
for (let i = 1; i <= 17; i++) { s = deferProp(s, 'abcdefghijklmnopq'.slice(0, i)); eq(`step ${i}: still all typed`, s.text, 'abcdefghijklmnopq'); }
eq('caught up: nothing pending', s.sent, []);

// Backspace back to a value sent before: the late commits of the longer one don't bring it back
s = deferInit('');
for (const v of ['o', 'or', 'org', 'or', 'o']) s = deferTyped(s, v);
for (const v of ['or', 'org', 'or']) { s = deferProp(s, v); eq(`backspace, late ${v}`, s.text, 'o'); }
s = deferProp(s, 'o');
eq('backspace settled', [s.text, s.sent], ['o', []]);

// from outside: a page change clears it, a search from elsewhere fills it (even with keys still pending)
s = deferInit('');
for (const ch of 'vlc') s = deferTyped(s, s.text + ch);
s = deferProp(s, 'v');
s = deferProp(s, '');
eq('cleared from outside', [s.text, s.sent], ['', []]);
s = deferProp(deferTyped(deferInit('x'), 'xy'), 'newpipe');
eq('a search from elsewhere', s.text, 'newpipe');
eq('the same value again changes nothing', deferProp(s, 'newpipe'), s);
eq('undefined is empty', deferInit(undefined).text, '');

// sent only when the keys pause (SearchField's 150 ms): 16 keys at 30 ms, one value sent; an older value the app had
// (from an earlier pause) arriving late changes nothing, and the sent one settles it
s = deferInit('');
let text = '';
for (const ch of 'org.') { text += ch; s = { ...s, text }; }
s = deferTyped(s, text);                                        // a pause after "org."
for (const ch of 'videolan.vlc') { text += ch; s = { ...s, text }; }
s = deferTyped(s, text);                                        // the pause after the rest
s = deferProp(s, 'org.');
eq('paused sends: an earlier one arriving late', s.text, id);
s = deferProp(s, id);
eq('paused sends: settled', [s.text, s.sent], [id, []]);

// why SearchField keeps only what a committed render made (review 2026-12-14): a transition's render that sees 'a' and
// is then thrown away by the next key must not count, or the committed '' after it reads as a value from outside
s = deferTyped({ ...deferInit(''), text: 'a' }, 'a');
s = { ...s, text: 'ab' };                                       // "b" typed while the transition with 'a' was rendering
eq('an abandoned render ignored: the committed old value keeps the text', deferProp(s, '').text, 'ab');
eq('(applying the abandoned one would have cleared it)', deferProp(deferProp(s, 'a'), '').text, '');
eq('then the sent value commits', deferProp(s, 'a').text, 'ab');

// a field typed in for a long time without the app answering keeps a bounded list
s = deferInit('');
for (let i = 0; i < 1000; i++) s = deferTyped(s, `q${i}`);
eq('bounded', s.sent.length <= 256, true);
eq('the newest is kept', s.sent[s.sent.length - 1], 'q999');

console.log(process.exitCode ? 'textfield-defer: FAILED' : `textfield-defer: ${ok} ok`);
