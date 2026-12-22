// node server/tests/grab_name_test.mjs — the name the shell gives lord.wayland.grabKeys (sdk/switchermodel.js): the
// theme's table, the switcher's keys, and "+kbd" with two or more input sources (#529, server/src/wl/keygrab.c).
import assert from 'node:assert/strict';
import { grabNameWithSources, switcherGrabName } from '../../sdk/switchermodel.js';

// one source: the theme's name as it was, so ⌃⌥Space stays the Linux app's
assert.equal(grabNameWithSources('flow', 1), 'flow');
assert.equal(grabNameWithSources('', 1), '');
assert.equal(grabNameWithSources('classic+tab-alt', 0), 'classic+tab-alt');
// two or more: "+kbd" last, after the switcher's keys (the order keygrab_set reads)
assert.equal(grabNameWithSources('flow', 2), 'flow+kbd');
assert.equal(grabNameWithSources('', 3), '+kbd');
assert.equal(grabNameWithSources(switcherGrabName('workspaces-desktops', 'both'), 2), 'workspaces-desktops+tab-both+kbd');
assert.equal(grabNameWithSources(switcherGrabName('classic', 'theme'), 2), 'classic+kbd');
// a theme's own "+kbd" never decides: the person's sources do
assert.equal(grabNameWithSources('flow+kbd', 1), 'flow');
assert.equal(grabNameWithSources('flow+kbd+kbd', 2), 'flow+kbd');
// not a string: no table
assert.equal(grabNameWithSources(null, 1), '');
assert.equal(grabNameWithSources(undefined, 2), '+kbd');
console.log('grab_name_test: ok');
