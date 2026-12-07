// node server/tests/sound_repair_test.mjs — the two sound repairs at work (sdk/soundrepair.js, issue #332) over a
// made-up sound server: a card found on "pro-audio" gets its best profile once, after a wait, with a notice whose
// Undo is remembered as the person's choice; a default output with nothing connected gives way to one that has;
// neither on the login screen or an agent's desktop; a person's choice is never undone.
import assert from 'node:assert/strict';
import { createSoundRepair } from '../../sdk/soundrepair.js';

const P = (name, sinks, sources, priority, available = true) => ({ name, description: name, sinks, sources, priority, available });
const DUPLEX = 'output:analog-stereo+input:analog-stereo';
const OUT = 'output:analog-stereo';
const NAME = 'alsa_card.pci-0000_00_1f.3';
const card = (active) => ({ index: 46, name: NAME, description: 'Built-in Audio', api: 'alsa', bus: 'pci', activeProfile: active,
  profiles: [P('off', 0, 0, 0), P(DUPLEX, 1, 1, 6565), P(OUT, 1, 0, 6500), P('output:hdmi-stereo', 1, 0, 5900, false), P('pro-audio', 4, 1, 1)] });
const port = (name, available) => ({ name, description: name, priority: 1, available });
const sink = (index, name, c, def, ports) => ({ index, name, description: name.toUpperCase(), card: c, default: def, ports, activePort: ports[0].name });

function world(cards, sinks = [], memory = {}, act = true) {
  const w = { st: { connected: true, cards, sinks }, mem: memory, act, sent: [], notes: [], timers: [], saves: 0 };
  w.r = createSoundRepair({
    state: () => w.st, mem: () => w.mem, saveMem: (m) => { w.mem = m; w.saves++; }, canAct: () => w.act,
    setProfile: (c, p) => { w.sent.push(['profile', c, p]); const x = w.st.cards.find((k) => k.index === c); if (x) x.activeProfile = p; return true; },
    setDefault: (name) => { w.sent.push(['default', name]); for (const s of w.st.sinks) s.default = s.name === name; return true; },
    notify: (n) => w.notes.push(n), tr: (k, v) => `${k}${v ? JSON.stringify(v) : ''}`,
    later: (fn, ms) => { w.timers.push({ fn, ms }); return w.timers.length; },
  });
  w.fire = () => { const t = w.timers.shift(); t.fn(); };
  return w;
}

// ---- a card on "pro-audio": repaired once, after the wait ----
let w = world([card('pro-audio')]);
w.r.onState();
assert.equal(w.timers.length, 1);
assert.equal(w.timers[0].ms, 3000);
assert.deepEqual(w.sent, []);                                    // nothing yet
w.r.onState(); w.r.onState();                                    // more states meanwhile: still one wait
assert.equal(w.timers.length, 1);
w.fire();
assert.deepEqual(w.sent, [['profile', 46, OUT]]);
assert.deepEqual(w.mem.fixed, { [NAME]: 'pro-audio' });
assert.equal(w.notes.length, 1);
assert.match(w.notes[0].title, /fixed\.title/);
assert.match(w.notes[0].body, /fixed\.pro.*Built-in Audio/);
// the person puts it back on "pro-audio" by other means: it was repaired once, it stays
w.st.cards[0].activeProfile = 'pro-audio';
w.r.onState();
assert.equal(w.timers.length, 0);
// Undo: back to what it was, and remembered as the person's choice
w = world([card('pro-audio')]);
w.r.onState(); w.fire();
w.notes[0].undo();
assert.deepEqual(w.sent, [['profile', 46, OUT], ['profile', 46, 'pro-audio']]);
assert.deepEqual(w.mem.modes, { [NAME]: 'pro-audio' });
w.r.onState();
assert.equal(w.timers.length, 0);
// a second session with that memory, and one that never saw the repair but has the choice: nothing
w = world([card('pro-audio')], [], { modes: { [NAME]: 'pro-audio' } });
w.r.onState();
assert.equal(w.timers.length, 0);

// ---- WirePlumber gets there first: the wait ends on a card that is fine ----
w = world([card('pro-audio')]);
w.r.onState();
w.st.cards[0].activeProfile = DUPLEX;
w.fire();
assert.deepEqual(w.sent, []);
assert.equal(w.notes.length, 0);
assert.equal(w.saves, 0);                                        // not counted as repaired
// and it can still be repaired later
w.st.cards[0].activeProfile = 'pro-audio';
w.r.onState(); w.fire();
assert.deepEqual(w.sent, [['profile', 46, OUT]]);
assert.match(w.notes[0].body, /fixed\.pro/);

// ---- (review 2026-12-05) a card that is "off" is never turned on, even with no memory of repairs (an update) ----
w = world([card('off')]);
w.r.onState();
assert.equal(w.timers.length, 0);
assert.deepEqual(w.sent, []);

// ---- the person's own choice in Settings ----
w = world([card(DUPLEX)]);
assert.equal(w.r.choseMode(46, 'pro-audio'), true);
assert.deepEqual(w.sent, [['profile', 46, 'pro-audio']]);
assert.deepEqual(w.mem.modes, { [NAME]: 'pro-audio' });
w.r.onState();
assert.equal(w.timers.length, 0);                                // chosen: never repaired
assert.equal(w.r.choseMode(99, 'off'), false);                   // not a card of the state
assert.equal(w.sent.length, 1);

// ---- never on the login screen or an agent's desktop ----
w = world([card('pro-audio')], [], {}, false);
w.r.onState();
assert.equal(w.timers.length, 0);
w.act = true; w.r.onState(); w.act = false; w.fire();            // lost the monitor during the wait
assert.deepEqual(w.sent, []);

// ---- a command that could not be sent is not a repair ----
w = world([card('pro-audio')]);
w.r = createSoundRepair({ state: () => w.st, mem: () => w.mem, saveMem: (m) => { w.mem = m; w.saves++; }, canAct: () => true, setProfile: () => false,
  setDefault: () => false, notify: (n) => w.notes.push(n), tr: (k) => k, later: (fn) => { w.timers.push({ fn }); return 1; } });
w.r.onState(); w.fire();
assert.equal(w.saves, 0);
assert.equal(w.notes.length, 0);

// ---- the default output has nothing connected ----
const sinks = () => [sink(60, 'hdmi', 47, true, [port('hdmi-output-0', false)]), sink(61, 'speakers', 46, false, [port('analog-output-speaker', null)])];
w = world([card(DUPLEX)], sinks());
w.r.onState(); w.fire();
assert.deepEqual(w.sent, [['default', 'speakers']]);
assert.match(w.notes[0].title, /moved\.title.*SPEAKERS/);
assert.match(w.notes[0].body, /moved\.body.*HDMI/);
// something makes HDMI the default again: once per session, left alone
for (const s of w.st.sinks) s.default = s.name === 'hdmi';
w.r.onState();
assert.equal(w.timers.length, 0);
// Undo: HDMI again, as the person's own output
w = world([card(DUPLEX)], sinks());
w.r.onState(); w.fire();
w.notes[0].undo();
assert.deepEqual(w.sent, [['default', 'speakers'], ['default', 'hdmi']]);
assert.equal(w.mem.output, 'hdmi');
// the person chose HDMI in a list of outputs: never moved away from
w = world([card(DUPLEX)], sinks());
w.r.choseOutput('hdmi');
assert.equal(w.mem.output, 'hdmi');
w.r.onState();
assert.equal(w.timers.length, 0);
// both at once: the card first, then the output, one notice each
w = world([card('pro-audio')], sinks());
w.r.onState(); w.fire();
assert.deepEqual(w.sent, [['profile', 46, OUT], ['default', 'speakers']]);
assert.equal(w.notes.length, 2);

console.log('sound_repair_test: ok');
