// node server/tests/vmware_clip_model_test.mjs — Settings → Clipboard's VMware option (sdk/vmwareclipmodel.js, GitHub #76).
import assert from 'node:assert/strict';
import { vmwareClipShown, vmwareClipToggle, vmwareClipStatus } from '../../sdk/vmwareclipmodel.js';

// shown only when lord-server says the machine is a VMware guest
assert.equal(vmwareClipShown({ guest: true }), true);
assert.equal(vmwareClipShown({ guest: false }), false);
assert.equal(vmwareClipShown({ guest: 'yes' }), false);
assert.equal(vmwareClipShown({}), false);
assert.equal(vmwareClipShown(null), false);
assert.equal(vmwareClipShown(undefined), false);

// on asks first; off never does; no change does nothing
assert.deepEqual(vmwareClipToggle(true, false), { kind: 'confirm' });
assert.deepEqual(vmwareClipToggle(false, true), { kind: 'set', value: false });
assert.deepEqual(vmwareClipToggle(true, true), { kind: 'none' });
assert.deepEqual(vmwareClipToggle(false, false), { kind: 'none' });
assert.deepEqual(vmwareClipToggle(true, undefined), { kind: 'confirm' });     // the default (no key): off

// the line under the switch
const g = (o) => ({ guest: true, tools: true, enabled: true, running: true, ...o });
assert.equal(vmwareClipStatus(g(), false), null);                             // off: nothing to say
assert.equal(vmwareClipStatus(g(), true), null);                              // running
assert.equal(vmwareClipStatus(g({ tools: false }), true), 'noTools');
assert.equal(vmwareClipStatus(g({ tools: false, running: false }), true), 'noTools');
assert.equal(vmwareClipStatus(g({ running: false }), true), 'stopped');
assert.equal(vmwareClipStatus(g({ enabled: false, running: false }), true), null);   // lord-server hasn't read it yet
assert.equal(vmwareClipStatus(g({ guest: false }), true), null);
assert.equal(vmwareClipStatus(null, true), null);

console.log('vmware-clip-model: ok');
