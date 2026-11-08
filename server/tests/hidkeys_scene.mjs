// hidkeys_scene.mjs — the scene of tests/hidkeys_test.mjs (not run by itself): the shortcut dispatcher with the
// special keys and buttons of an MX Keys and an MX Master 3 (sdk/shortcuts.js, sdk/hiddevices.js), over a stub
// `lord` (the bundle's banner) whose lord.input says which device each key comes from. Prints one line per check:
// "ok <name>" or "FAIL <name> <detail>".
import * as rt from '@lordos/runtime';
import { settings, setKeyAction, startCapture, stopCapture, refreshDevices } from '../../sdk/index.js';
import { resetShortcuts } from '../../sdk/shortcuts.js';

const T = globalThis.__lordTest;
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};
const KB = '046d:408a', MOUSE = '046d:4082', OTHER = '1234:5678';
const heard = [];
rt.addListener('keydown', (e) => heard.push(e.code));
// a key as lord-server sends it (js_key / js_button_key), from a device
const key = (code, src = KB, mods = 0) => {
  T.source = src;
  globalThis.__lordKey(code, 1, '', '', '', mods);
  globalThis.__lordKey(code, 0, '', '', '', mods);
  T.source = '';
};
const calls = (prefix) => T.calls.filter((c) => c.startsWith(prefix));
const reset = () => { T.calls.length = 0; heard.length = 0; };

resetShortcuts();
refreshDevices();

// the MX Keys' F20 (its microphone key, by profile) is kept from Linux apps on that keyboard only, from the start
check('claims at start', T.claims.at(-1), [{ vendor: 0x46d, product: 0x408a, code: 190 }]);

// defaults
reset(); key(0x24f);
check('Do Not Disturb key turns it on', settings.get().notifications?.dnd, true);
key(0x24f);
check('and off', settings.get().notifications?.dnd, false);
reset(); key(248);
check('microphone key mutes the default microphone', calls('setMute:source'), ['setMute:source:7:true']);
reset(); key(190);
check("MX Keys' F20 is its microphone key", calls('setMute:source'), ['setMute:source:7:true']);
check('and no app hears it', heard, []);
reset(); key(190, OTHER);
check("another keyboard's F20 goes on", heard, [190]);
check('and mutes nothing', calls('setMute'), []);
reset(); key(152);
check('lock key locks', calls('lock'), ['lock']);
reset(); key(115);
check('volume up still works (BASE)', calls('setVolume'), ['setVolume:sink:31:0.45']);
reset(); key(0x24a);
check('dictation key does nothing and goes nowhere', [heard, T.calls], [[], []]);
reset(); key(158);
check('Back goes on to the app in front', heard, [158]);
reset(); key(30);
check('a letter goes on', heard, [30]);

// the person's choices, per device
reset();
setKeyAction(KB, 0x24a, 'dnd');
setKeyAction(KB, 183, 'nav.back');
setKeyAction(MOUSE, 0x113, 'lock');
setKeyAction(KB, 30, 'lock');                                   // refused: a letter types
check('claims follow the choices', T.claims.at(-1), [
  { vendor: 0x46d, product: 0x408a, code: 183 }, { vendor: 0x46d, product: 0x408a, code: 586 },
  { vendor: 0x46d, product: 0x4082, code: 275 }, { vendor: 0x46d, product: 0x408a, code: 190 },
]);
check('a letter is never assigned', settings.get().inputDevices[KB].keys['30'], undefined);
key(0x24a);
check('dictation key now toggles Do Not Disturb', settings.get().notifications?.dnd, true);
key(0x24a);
reset(); key(183);
check('F13 given Back taps Back', T.taps, [158]);
check('and F13 itself reaches no app', heard, []);
reset(); key(183, OTHER);
check("another keyboard's F13 goes on", heard, [183]);
reset(); key(0x113, MOUSE);                                    // a claimed button arrives as a key (js_button_key)
check('mouse back button given Lock locks', calls('lock'), ['lock']);
setKeyAction(MOUSE, 0x113, null);
check('back to the default: no claim for it', T.claims.at(-1).some((c) => c.code === 275), false);

// a mouse's back and forward over LordOS, not claimed: Back and Forward to the LordOS app's key listeners only
reset();
T.source = MOUSE;
let downs = 0;
globalThis.__lordEvent('down', 0, 5, 5, 3);
globalThis.__lordEvent('up', 0, 5, 5, 3);
globalThis.__lordEvent('down', 0, 5, 5, 4);
T.source = '';
check('back and forward buttons reach Files as its Back and Forward keys', heard, [158, 159]);
check('without a tap to whatever has the keyboard', T.taps.length, 1);
rt.addListener('pointerdown', () => { downs++; });
T.source = MOUSE;
globalThis.__lordEvent('down', 0, 5, 5, 3);
T.source = '';
check('and they are no click', downs, 0);

// Settings' "Press a key…"
reset();
const got = [];
startCapture(KB, (r) => got.push(r));
key(30);
check('capture refuses a letter and keeps waiting', got, [{ code: 30, refused: true }]);
key(0x24a, OTHER);
check('another device is not captured', got.length, 1);
key(0x24a);
check('capture takes a special key', got.at(-1), { code: 0x24a });
check('and nothing else ran or heard it', [heard.filter((c) => c !== 0x24a), settings.get().notifications?.dnd], [[], false]);
startCapture(MOUSE, (r) => got.push(r));
T.source = MOUSE;
globalThis.__lordEvent('down', 0, 5, 5, 4);
globalThis.__lordEvent('up', 0, 5, 5, 4);
T.source = '';
check('capture takes a mouse button', got.at(-1), { code: 0x114 });
startCapture(KB, (r) => got.push(r));
key(1);
check('Esc cancels', got.at(-1), null);
stopCapture();
