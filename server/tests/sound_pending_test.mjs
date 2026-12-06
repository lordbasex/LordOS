// node server/tests/sound_pending_test.mjs — (review 2026-12-05, Hands) sdk/sound.js's pending choice: Settings →
// Sound's "use the headset's microphone" switches the headset to headset mode and makes its microphone the default when
// it appears (a later state, a native callback whose run is not the agent's). When lord-server refused that switch (an
// AI agent's input never brings up a microphone: js_sound.c setProfile), nothing waits, so no later setDefault of the
// microphone runs, whoever presses a key meanwhile. A switch that was made still ends in the default.
import assert from 'node:assert/strict';

const P = (name, sinks, sources, priority) => ({ name, description: name, sinks, sources, priority, available: true });
const headset = (active) => ({ index: 57, name: 'bluez_card.00_AA', description: 'Test Headset', api: 'bluez5', bus: 'bluetooth', activeProfile: active,
  profiles: [P('off', 0, 0, 0), P('a2dp-sink', 1, 0, 19), P('headset-head-unit', 1, 1, 2)] });
const before = { connected: true, cards: [headset('a2dp-sink')], sinks: [{ index: 70, name: 'bluez_output.a2dp', card: 57, default: true }],
  sources: [{ index: 80, name: 'alsa_input.builtin', card: 46, monitorOf: -1, default: true }], inputs: [], outputs: [] };
const after = { ...before, cards: [headset('headset-head-unit')],
  sources: [...before.sources, { index: 81, name: 'bluez_input.00_AA', card: 57, monitorOf: -1, default: false }] };

const sent = [];
let allowProfile = false;
globalThis.lord = { sound: {
  state: () => before,
  setProfile: (card, profile) => { sent.push(['profile', card, profile, allowProfile]); return allowProfile; },
  setDefault: (kind, name) => { sent.push(['default', kind, name]); return true; },
} };
const { sound } = await import('../../sdk/sound.js');

// refused (an agent's input): nothing waits, and the state where the headset is in headset mode sets no default
allowProfile = false;
assert.equal(sound.useHeadsetMic(57), false);
globalThis.__lordSound('state', after);
assert.deepEqual(sent.filter((x) => x[0] === 'default'), [], 'a refused switch leaves nothing that sets the microphone later');

// the person's own: the switch goes, and the microphone becomes the default when it appears
sent.length = 0;
globalThis.__lordSound('state', before);
allowProfile = true;
sound.useHeadsetMic(57);
globalThis.__lordSound('state', after);
assert.deepEqual(sent.filter((x) => x[0] === 'default'), [['default', 'source', 'bluez_input.00_AA']]);
console.log('sound-pending-test: ok');
