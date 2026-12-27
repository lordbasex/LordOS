// ime_field_scene.mjs — the scene of `node tests/focus_scene_test.mjs ime_field_scene.mjs` (not run by itself): what a field
// tells the input method while it keeps the focus (GitHub #537). A field that turns into a password one leaves it at once, a
// password shown lets no word be remembered, and the switch in Settings counts for the field being typed in. Prints
// "ok <name>" or "FAIL <name> <detail>".
import React, { useState } from 'react';
import * as rt from '@lordos/runtime';
import { TextInput } from '../../sdk/components.jsx';
import { settings } from '../../sdk/settings.js';

const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, got, want) => console.log(got === want ? `ok ${name}` : `FAIL ${name} got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`);

let now = 'nothing';
globalThis.lord.ime = { setContext: (on, words) => { now = on ? `on ${words}` : 'off'; }, reset: () => {}, info: () => ({ words: 0 }), forgetWords: () => true };
let setSecure;
function Scene() {
  const [secure, set] = useState(false);
  setSecure = set;
  return h(TextInput, { value: 'x', onChange: () => {}, autoFocus: true, secure });
}
rt.render(h(Scene));
await flush();
check('an ordinary field', now, 'on keep');
settings.set({ imeWords: false });
check('switched off with the focus', now, 'on ');
settings.set({ imeWords: true });
check('and on again', now, 'on keep');
setSecure(true);
await flush();
check('it turns into a password field with the focus', now, 'off');
setSecure(false);
await flush();
check('the password shown: nothing remembered', now, 'on use');

process.exit(0);
