// node server/tests/sound_card_model_test.mjs — a built-in card's output mode and the two repairs LordOS makes by
// itself (sdk/soundcardmodel.js, issue #332). The cards are shaped like lord.sound.state().cards with the profile
// names PipeWire 1.4 gives an Intel HDA card and its HDMI outputs.
import assert from 'node:assert/strict';
import {
  isModeCard, stuckProfile, parseProfile, modeLabel, modeChoices, hasModes, bestProfile, cardRepair, cardRepairs,
  afterRepair, afterModeChoice, nothingConnected, outputMove,
} from '../../sdk/soundcardmodel.js';

const P = (name, sinks, sources, priority, available = true, description = name) => ({ name, description, sinks, sources, priority, available });
const DUPLEX = 'output:analog-stereo+input:analog-stereo';
const builtin = (active, extra = {}) => ({
  index: 46, name: 'alsa_card.pci-0000_00_1f.3', description: 'Built-in Audio', api: 'alsa', bus: 'pci', activeProfile: active,
  profiles: [P('off', 0, 0, 0), P(DUPLEX, 1, 1, 6565), P('output:analog-stereo', 1, 0, 6500), P('input:analog-stereo', 0, 1, 65),
    P('output:hdmi-stereo', 1, 0, 5900, false), P('output:hdmi-stereo-extra1', 1, 0, 5700), P('output:hdmi-surround71-extra1', 1, 0, 600),
    P('pro-audio', 4, 1, 1)],
  ...extra,
});
const headset = (active) => ({ index: 57, name: 'bluez_card.00_AA_01_01_00_01', description: 'Test Headset', api: 'bluez5', bus: 'bluetooth',
  activeProfile: active, profiles: [P('off', 0, 0, 0), P('a2dp-sink', 1, 0, 19)] });
// t() for the tests: the key's last word, with its values
const tr = (key, v) => `${key.replace('settings.sound.mode.', '')}${v && v.name ? `<${v.name}>` : ''}${v && v.n ? `[${v.n}]` : ''}`;

// ---- which cards have a mode, and which are stuck ----
assert.equal(isModeCard(builtin(DUPLEX)), true);
assert.equal(isModeCard(headset('a2dp-sink')), false);
assert.equal(isModeCard(null), false);
assert.equal(stuckProfile(builtin('pro-audio')), 'pro-audio');
assert.equal(stuckProfile(builtin('off')), 'off');
assert.equal(stuckProfile(builtin(DUPLEX)), null);
assert.equal(stuckProfile(headset('off')), null);                       // a headset's "off" is btaudiomodel.js's

// ---- names ----
assert.deepEqual(parseProfile('off'), { kind: 'off' });
assert.deepEqual(parseProfile('pro-audio'), { kind: 'pro' });
assert.deepEqual(parseProfile(DUPLEX), { kind: 'parts', out: { dev: 'analog', layout: 'stereo', ch: '', n: 0 }, mic: 'plain' });
assert.deepEqual(parseProfile('output:hdmi-surround71-extra2').out, { dev: 'hdmi', layout: 'surround', ch: '7.1', n: 3 });
assert.deepEqual(parseProfile('output:analog-surround-51').out, { dev: 'analog', layout: 'surround', ch: '5.1', n: 0 });
assert.equal(parseProfile('input:mono-fallback').mic, 'plain');
for (const odd of ['HiFi', 'HiFi (Headphones, Mic1)', 'output:multichannel-output', 'output:analog-stereo+output:hdmi-stereo', 'input:', '', null,
  'output:analog-stereo+input:multichannel-input', 'output:analog-surround-99']) {
  assert.equal(parseProfile(odd).kind, 'other', String(odd));
}
assert.equal(modeLabel('off', tr), 'off');
assert.equal(modeLabel('pro-audio', tr), 'pro');
assert.equal(modeLabel(P(DUPLEX, 1, 1, 1), tr), 'withMic<analogStereo>');
assert.equal(modeLabel('output:analog-stereo', tr), 'analogStereo');
assert.equal(modeLabel('output:hdmi-stereo', tr), 'hdmiStereo');
assert.equal(modeLabel('output:hdmi-stereo-extra1', tr), 'hdmiStereo (2)');
assert.equal(modeLabel('output:hdmi-surround71-extra1+input:analog-stereo', tr), 'withMic<hdmiSurround[7.1] (2)>');
assert.equal(modeLabel('output:analog-surround-51', tr), 'analogSurround[5.1]');
assert.equal(modeLabel('output:iec958-stereo', tr), 'digitalStereo');
assert.equal(modeLabel('input:analog-stereo', tr), 'micOnly');
// a name this doesn't know keeps the server's own words (a card described by alsa-ucm-conf), else its name
assert.equal(modeLabel(P('HiFi', 1, 1, 8000, true, 'Play HiFi quality Music'), tr), 'Play HiFi quality Music');
assert.equal(modeLabel('output:analog-mono', tr), 'output:analog-mono');
assert.equal(modeLabel({ name: 'HiFi' }, tr), 'HiFi');

// ---- the pop-up's rows ----
let rows = modeChoices(builtin('pro-audio'), tr);
assert.deepEqual(rows.map((r) => r[0]), [DUPLEX, 'output:analog-stereo', 'output:hdmi-stereo-extra1', 'output:hdmi-surround71-extra1', 'input:analog-stereo', 'pro-audio', 'off']);
assert.equal(rows[0][1], 'withMic<analogStereo>');
// nothing connected: left out, unless it is the mode the card is in (then it says so)
rows = modeChoices(builtin('output:hdmi-stereo'), tr);
assert.deepEqual(rows.find((r) => r[0] === 'output:hdmi-stereo'), ['output:hdmi-stereo', 'notConnected<hdmiStereo>']);
assert.deepEqual(modeChoices(headset('a2dp-sink'), tr), []);
// two rows that would read the same get the server's description
rows = modeChoices({ ...builtin('a'), profiles: [P('a', 1, 0, 2, true, 'First'), P('b', 1, 0, 1, true, 'First'), P('c', 1, 0, 0, true, 'Third')] }, tr);
assert.deepEqual(rows.map((r) => r[1]), ['First', 'First', 'Third']);
rows = modeChoices({ ...builtin('x'), profiles: [P('output:analog-stereo', 1, 0, 2, true, 'Speakers'), P('output:analog-stereo', 1, 0, 1, true, 'Line out')] }, tr);
assert.deepEqual(rows.map((r) => r[1]), ['analogStereo — Speakers', 'analogStereo — Line out']);
assert.equal(hasModes(builtin(DUPLEX)), true);
assert.equal(hasModes({ ...builtin('off'), profiles: [P('off', 0, 0, 0)] }), false);
assert.equal(hasModes(headset('a2dp-sink')), false);
assert.equal(hasModes(builtin('off')), true);
// a graphics card's HDMI audio, off with no display connected: nothing to use now, no row; on "pro-audio" it has one
const idleHdmi = { index: 47, name: 'alsa_card.pci-0000_01_00.1', api: 'alsa', bus: 'pci', activeProfile: 'off',
  profiles: [P('off', 0, 0, 0), P('output:hdmi-stereo', 1, 0, 5900, false), P('pro-audio', 1, 0, 1)] };
assert.equal(hasModes(idleHdmi), false);
assert.equal(hasModes({ ...idleHdmi, activeProfile: 'pro-audio' }), true);

// ---- the profile a stuck card gets ----
// (review 2026-12-05) leaving "pro-audio": an output-only profile first, even when the one with the microphone has a
// higher priority (a profile that adds inputs is a microphone LordOS would bring up by itself)
assert.equal(bestProfile(builtin('pro-audio')).name, 'output:analog-stereo');
// never one with nothing connected, whatever its priority
assert.equal(bestProfile({ ...builtin('pro-audio'), profiles: [P('pro-audio', 2, 0, 1), P('output:hdmi-stereo', 1, 0, 9000, false), P('output:analog-stereo', 1, 0, 10)] }).name, 'output:analog-stereo');
// a profile with more inputs than "pro-audio" exposed only when it is the card's only usable one that plays
assert.equal(bestProfile({ ...builtin('pro-audio'), profiles: [P('pro-audio', 2, 0, 1), P(DUPLEX, 1, 1, 6565)] }).name, DUPLEX);
assert.equal(bestProfile({ ...builtin('pro-audio'), profiles: [P('pro-audio', 2, 0, 1), P(DUPLEX, 1, 1, 6565), P('output:analog-surround-51+input:analog-stereo', 1, 1, 100)] }), null);
// no inputs added when "pro-audio" already had them (its raw input): the duplex profile then goes before nothing
assert.equal(bestProfile({ ...builtin('pro-audio'), profiles: [P('pro-audio', 2, 1, 1), P(DUPLEX, 1, 1, 6565), P('output:analog-surround-51+input:analog-stereo', 1, 1, 100)] }).name, DUPLEX);
// a card with no output at all (a USB microphone on "pro-audio"): its best input, no more inputs than it had
assert.equal(bestProfile({ ...builtin('pro-audio'), profiles: [P('pro-audio', 0, 1, 1), P('input:mono-fallback', 0, 1, 1), P('input:analog-stereo', 0, 1, 65)] }).name, 'input:analog-stereo');
// nothing but "off" and "pro-audio", or nothing connected: none
assert.equal(bestProfile({ ...builtin('pro-audio'), profiles: [P('off', 0, 0, 0), P('pro-audio', 2, 0, 1)] }), null);
assert.equal(bestProfile({ ...builtin('pro-audio'), profiles: [P('pro-audio', 2, 0, 1), P('output:hdmi-stereo', 1, 0, 5900, false)] }), null);
// a card that is not on "pro-audio" has no repair profile
assert.equal(bestProfile(builtin('off')), null);

// ---- the repair: once per card, never against the person ----
const none = { modes: {}, fixed: {}, output: '', moved: [] };
assert.deepEqual(cardRepair(builtin('pro-audio'), none), { card: 46, name: 'alsa_card.pci-0000_00_1f.3', label: 'Built-in Audio', from: 'pro-audio', to: 'output:analog-stereo' });
// (review 2026-12-05) a card that is "off" is the person's or WirePlumber's decision: never turned on, even on an
// install updated from a version that did not remember repairs (settings.sound.fixed and modes empty)
assert.equal(cardRepair(builtin('off'), null), null);
assert.equal(cardRepair(builtin('off'), none), null);
// a webcam's microphone the person turned off: turning it on would be a new microphone source
const webcam = { index: 52, name: 'alsa_card.usb-046d_HD_Pro_Webcam_C920-02', description: 'HD Pro Webcam C920', api: 'alsa', bus: 'usb', activeProfile: 'off',
  profiles: [P('off', 0, 0, 0), P('input:analog-stereo', 0, 1, 65), P('pro-audio', 0, 1, 1)] };
assert.equal(cardRepair(webcam, none), null);
// a graphics card's HDMI audio the person turned off, with a display connected that plays: stays off
const gpuHdmiOff = { index: 48, name: 'alsa_card.pci-0000_03_00.1', description: 'Navi HDMI Audio', api: 'alsa', bus: 'pci', activeProfile: 'off',
  profiles: [P('off', 0, 0, 0), P('output:hdmi-stereo', 1, 0, 5900, true), P('pro-audio', 1, 0, 1)] };
assert.equal(cardRepair(gpuHdmiOff, none), null);
assert.equal(cardRepair(builtin(DUPLEX), none), null);                  // nothing to repair
assert.equal(cardRepair(headset('off'), none), null);                   // not this model's
// an HDMI card (a graphics card's) that WirePlumber keeps "off" because no display is connected: left alone
const hdmiCard = { index: 47, name: 'alsa_card.pci-0000_01_00.1', description: 'HDMI Audio', api: 'alsa', bus: 'pci', activeProfile: 'off',
  profiles: [P('off', 0, 0, 0), P('output:hdmi-stereo', 1, 0, 5900, false), P('pro-audio', 1, 0, 1)] };
assert.equal(cardRepair(hdmiCard, none), null);
// the person chose a mode for this card (Pro Audio in Settings, or Undo on the notice): never touched again, whatever
// it is on now
let mem = afterModeChoice(none, 'alsa_card.pci-0000_00_1f.3', 'pro-audio');
assert.equal(cardRepair(builtin('pro-audio'), mem), null);
assert.equal(cardRepair(builtin('off'), mem), null);
assert.equal(cardRepair(builtin('pro-audio'), afterModeChoice(none, 'alsa_card.pci-0000_00_1f.3', DUPLEX)), null);
assert.notEqual(cardRepair({ ...builtin('pro-audio'), index: 50, name: 'alsa_card.usb-Other' }, mem), null);   // another card is its own
// repaired once: if it is back on "pro-audio" later, somebody put it there
mem = afterRepair(none, cardRepair(builtin('pro-audio'), none));
assert.deepEqual(mem.fixed, { 'alsa_card.pci-0000_00_1f.3': 'pro-audio' });
assert.equal(cardRepair(builtin('pro-audio'), mem), null);
assert.equal(cardRepair(builtin('off'), mem), null);
assert.deepEqual(none, { modes: {}, fixed: {}, output: '', moved: [] });           // mem is never changed in place
// a card named like an object's own members is a name like any other
assert.notEqual(cardRepair({ ...builtin('pro-audio'), name: 'constructor' }, none), null);
assert.notEqual(cardRepair({ ...builtin('pro-audio'), name: 'toString' }, { modes: {}, fixed: {} }), null);
// the whole state
assert.deepEqual(cardRepairs({ connected: true, cards: [builtin('pro-audio'), headset('off'), hdmiCard, builtin(DUPLEX), webcam, gpuHdmiOff] }, none).map((r) => r.card), [46]);
assert.deepEqual(cardRepairs({ connected: false, cards: [builtin('pro-audio')] }, none), []);
assert.deepEqual(cardRepairs(null, none), []);
assert.deepEqual(cardRepairs({ cards: 'x' }, none), []);

// ---- the default output has nothing connected ----
const port = (name, available) => ({ name, description: name, priority: 1, available });
const sink = (index, name, card, def, ports, activePort) => ({ index, name, description: `D ${name}`, card, default: !!def, ports: ports || [], activePort: activePort || (ports && ports[0] ? ports[0].name : '') });
const hdmiDead = (def) => sink(60, 'alsa_output.hdmi', 47, def, [port('hdmi-output-0', false)]);
const speakers = (def) => sink(61, 'alsa_output.analog', 46, def, [port('analog-output-speaker', null), port('analog-output-headphones', false)]);
const tv = (def) => sink(62, 'alsa_output.hdmi2', 47, def, [port('hdmi-output-1', true)]);
const dummy = sink(63, 'auto_null', -1, false, []);
assert.equal(nothingConnected(hdmiDead()), true);
assert.equal(nothingConnected(speakers()), false);                      // its port can't tell: never taken as dead
assert.equal(nothingConnected(tv()), false);
assert.equal(nothingConnected(dummy), false);
assert.equal(nothingConnected({ ports: [port('a', false), port('b', false)], activePort: '' }), true);
assert.equal(nothingConnected({ ports: [port('a', false), port('b', null)], activePort: '' }), false);
assert.equal(nothingConnected(null), false);
// the report: the default output is an HDMI output with nothing that plays, and the speakers are there
assert.deepEqual(outputMove({ connected: true, sinks: [hdmiDead(true), speakers()] }, none),
  { from: 'alsa_output.hdmi', to: 'alsa_output.analog', fromLabel: 'D alsa_output.hdmi', toLabel: 'D alsa_output.analog' });
// an output that says something is connected goes before one that can't tell
assert.equal(outputMove({ sinks: [hdmiDead(true), speakers(), tv()] }, none).to, 'alsa_output.hdmi2');
// nothing better to move to: a dummy output, or another dead one
assert.equal(outputMove({ sinks: [hdmiDead(true), dummy] }, none), null);
assert.equal(outputMove({ sinks: [hdmiDead(true), { ...hdmiDead(), index: 70, name: 'alsa_output.hdmi3' }] }, none), null);
// a default output that works, or can't tell: left alone
assert.equal(outputMove({ sinks: [speakers(true), tv()] }, none), null);
assert.equal(outputMove({ sinks: [tv(true), speakers()] }, none), null);
// the person chose that output: never moved away from
assert.equal(outputMove({ sinks: [hdmiDead(true), speakers()] }, { ...none, output: 'alsa_output.hdmi' }), null);
assert.notEqual(outputMove({ sinks: [hdmiDead(true), speakers()] }, { ...none, output: 'alsa_output.analog' }), null);
// once per output and session: if it is the default again, somebody put it there
assert.equal(outputMove({ sinks: [hdmiDead(true), speakers()] }, { ...none, moved: ['alsa_output.hdmi'] }), null);
// no default at all, no state, not connected
assert.equal(outputMove({ sinks: [hdmiDead(), speakers()] }, none), null);
assert.equal(outputMove(null, none), null);
assert.equal(outputMove({ connected: false, sinks: [hdmiDead(true), speakers()] }, none), null);

console.log('sound_card_model_test: ok');
