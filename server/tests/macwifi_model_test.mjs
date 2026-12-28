// macwifi_model_test.mjs — when Broadcom's Wi-Fi driver is offered and what the question says (sdk/macwifimodel.js)
import assert from 'node:assert/strict';
import { macWifiState, shouldAsk, questionLines, outcome, progressOf } from '../../sdk/macwifimodel.js';

const mac = macWifiState({ match: true, model: 'MacBookPro11,1', chip: 'BCM4360', installed: false, active: false, store: true });
assert.equal(shouldAsk(mac, undefined, true), true);
assert.equal(shouldAsk(mac, { asked: true }, true), false, 'an answer is remembered');
assert.equal(shouldAsk(mac, {}, false), false, 'an account without administration isn\'t asked');
assert.equal(shouldAsk({ ...mac, installed: true }, {}, true), false);
for (const raw of [null, undefined, 'x', {}, { match: 'yes' }, { match: 1 }]) assert.equal(shouldAsk(macWifiState(raw), {}, true), false, 'any other computer');

assert(!questionLines(mac).includes('shell.macwifi.free'), 'no free driver works on the BCM4360');
assert(questionLines({ ...mac, chip: 'BCM4331' }).includes('shell.macwifi.free'));
assert(questionLines({ ...mac, store: false }).includes('shell.macwifi.online'));
for (const k of ['shell.macwifi.closed', 'shell.macwifi.flaws', 'shell.macwifi.remove']) assert(questionLines(mac).includes(k), `the question always says ${k}`);

assert.equal(outcome('macwifi.ready', true), 'ready');
assert.equal(outcome('macwifi.restart', false), 'restart');
assert.equal(outcome('macwifi.restart', true), 'install', 'a live session forgets it when it restarts');

let p = 0;
for (const l of ['progress download 10 10', 'progress unpack 1 20', 'progress unpack 20 20', 'x', 'progress configure 1 20', 'progress configure 20 20']) { const n = progressOf(l, p); assert(n >= p && n < 1); p = n; }
assert.equal(progressOf('progress unpack 1 0', 0.3), 0.3);
console.log('macwifi model: ok');
