// hiddevice_test.mjs — special keys and buttons: capability bitmaps, device profiles, what a press does and what
// is kept from apps (sdk/hiddevicemodel.js, assets/devices/profiles.json).
//   node tests/hiddevice_test.mjs
import assert from 'node:assert/strict';
import fs from 'node:fs';
import {
  decodeBits, deviceId, parseDeviceId, deviceKinds, matchProfile, defaultAction, resolveAction, cleanPrefs, claimList, deviceKeys,
  validAction, isAssignable, isRepeatable, auxCode, SPECIAL_KEYS, ACTIONS, BTN_SIDE, BTN_EXTRA, BTN_TASK,
} from '../sdk/hiddevicemodel.js';

const PROFILES = JSON.parse(fs.readFileSync(new URL('../assets/devices/profiles.json', import.meta.url), 'utf8'));

// /proc/bus/input/devices on the maintainer's machine (2026-11-08)
const MX_KEYS = { name: 'Logitech MX Keys', bus: 3, vendor: 0x046d, product: 0x408a, keyboard: true, mouse: true,
  keys: '3f00033fff 0 0 483ffff17aff32d bfd4444600000000 ffff0001 130ff38b17d007 ffff7bfad941dfff ffbeffdfffefffff fffffffffffffffe', rel: '1943' };
const MX_MASTER = { name: 'Logitech MX Master 3', bus: 3, vendor: 0x046d, product: 0x4082, keyboard: true, mouse: true,   // hid-logitech-hidpp gives it a full set of keys
  keys: 'ffff0000 1000000000007 ff9f207ac14057ff febeffdfffefffff fffffffffffffffe', rel: '1943' };

// ---- bitmaps ----
const kb = decodeBits(MX_KEYS.keys);
assert.equal(kb.size, 295);
for (const c of [1, 30, 113, 114, 115, 140, 152, 163, 164, 165, 190, 204, 217, 224, 225, 229, 230, 0x249, 0x24a, BTN_SIDE, BTN_TASK]) assert.ok(kb.has(c), `MX Keys ${c}`);
for (const c of [0, 248, 0x24f, 0x27a]) assert.ok(!kb.has(c), `MX Keys not ${c}`);   // no KEY_MICMUTE, KEY_DO_NOT_DISTURB here
const ms = decodeBits(MX_MASTER.keys);
assert.equal(ms.size, 179);
for (const c of [0x110, 0x111, 0x112, BTN_SIDE, BTN_EXTRA, 0x115, 0x116, BTN_TASK, 0x11f]) assert.ok(ms.has(c));
assert.ok(!ms.has(0x249));
assert.deepEqual([...decodeBits('1943')].sort((a, b) => a - b), [0, 1, 6, 8, 11, 12]);   // X, Y, HWHEEL, WHEEL, WHEEL_HI_RES, HWHEEL_HI_RES
assert.equal(decodeBits('0').size, 0);
assert.equal(decodeBits('').size, 0);
assert.equal(decodeBits('xyz 12').size, 0);                     // malformed: nothing
assert.equal(decodeBits('12345678901234567').size, 0);          // a word longer than 64 bits
assert.equal(decodeBits(null).size, 0);
assert.deepEqual([...decodeBits('1 0')], [64]);
assert.deepEqual([...decodeBits('8000000000000000')], [63]);

// ---- ids and kinds ----
assert.equal(deviceId(MX_KEYS), '046d:408a');
assert.deepEqual(parseDeviceId('046d:4082'), { vendor: 0x46d, product: 0x4082 });
assert.equal(parseDeviceId('46d:4082'), null);
assert.equal(parseDeviceId('../x'), null);
assert.deepEqual(deviceKinds(MX_KEYS, null), ['keyboard']);                 // "MX Keys": a keyboard, though it declares a pointer
assert.deepEqual(deviceKinds(MX_MASTER, null), ['keyboard', 'mouse']);     // neither word in its name: both lists…
assert.deepEqual(deviceKinds(MX_MASTER, matchProfile(PROFILES, MX_MASTER)), ['mouse']);   // …but its profile says mouse
assert.deepEqual(deviceKinds({ ...MX_MASTER, name: 'Receiver' }, null), ['keyboard', 'mouse']);
assert.deepEqual(deviceKinds({ ...MX_MASTER, name: 'Receiver' }, { kind: 'mouse' }), ['mouse']);
assert.deepEqual(deviceKinds({ name: 'Wireless Mouse', keyboard: true, mouse: true }, null), ['mouse']);
assert.deepEqual(deviceKinds({ name: 'USB Keyboard', keyboard: true, mouse: false }, null), ['keyboard']);
assert.deepEqual(deviceKinds({ name: 'Touchpad', touch: true, mouse: true }, null), []);

// ---- profiles ----
assert.equal(matchProfile(PROFILES, MX_KEYS).id, 'logitech-mx-keys');
assert.equal(matchProfile(PROFILES, MX_MASTER).id, 'logitech-mx-master-3');
assert.equal(matchProfile(PROFILES, { ...MX_MASTER, bus: 5, product: 0xb035, name: 'MX Master 3S B Mouse' }).id, 'logitech-mx-master-3s');
assert.equal(matchProfile(PROFILES, { ...MX_MASTER, bus: 5, product: 0x1234, name: 'MX Master 3S B Mouse' }).id, 'logitech-mx-master-3s');  // by name
assert.equal(matchProfile(PROFILES, { ...MX_KEYS, bus: 5, product: 0x9999, name: 'MX Keys S' }).id, 'logitech-mx-keys');
assert.equal(matchProfile(PROFILES, { ...MX_KEYS, bus: 5, product: 0x9999, name: 'MX Mechanical Mini' }).id, 'logitech-mx-keys');
assert.equal(matchProfile(PROFILES, { ...MX_KEYS, bus: 5, name: 'Keyboard' }), null);   // the id with another bus, and another name
assert.equal(matchProfile(PROFILES, { ...MX_MASTER, keyboard: false, product: 0x408a, name: '' }), null); // a keyboard's id on a mouse
assert.equal(matchProfile(PROFILES, { name: 'AT Translated Set 2 keyboard', bus: 17, vendor: 1, product: 1, keyboard: true }), null);
assert.equal(matchProfile({ profiles: [{ id: 'x', names: ['(['] }] }, { name: 'a', keyboard: true }), null);   // a bad pattern never matches
assert.equal(matchProfile(null, MX_KEYS), null);
// every profile key is a code the catalog or the rules know, with a valid action
for (const p of PROFILES.profiles) {
  for (const k of p.keys) {
    if (k.info) { assert.ok(['firmware', 'hscroll', 'hidpp'].includes(k.info)); continue; }
    assert.ok(isAssignable(k.code), `${p.id} ${k.code}`);
    if (k.action) assert.ok(validAction(k.action));
  }
}

// ---- defaults and choices ----
const mxk = matchProfile(PROFILES, MX_KEYS);
assert.equal(defaultAction(0x249, null), 'emoji');
assert.equal(defaultAction(0x24a, null), 'none');                // dictation: nothing, until LordOS has dictation
assert.equal(defaultAction(0x24f, null), 'dnd');
assert.equal(defaultAction(248, null), 'mic.mute');
assert.equal(defaultAction(190, null), 'pass');                  // F20 is the app's…
assert.equal(defaultAction(190, mxk), 'mic.mute');               // …but an MX Keys' F20 is its microphone key
assert.equal(defaultAction(140, null), 'app:calculator');
assert.equal(defaultAction(204, null), 'launcher');
assert.equal(defaultAction(152, null), 'lock');
assert.equal(defaultAction(217, null), 'search');
assert.equal(defaultAction(99, null), 'screenshot.full');
assert.equal(defaultAction(0x27a, null), 'screenshot.area');
assert.equal(defaultAction(158, null), 'pass');
assert.equal(defaultAction(BTN_SIDE, null), 'nav.back');
assert.equal(defaultAction(BTN_EXTRA, null), 'nav.forward');
assert.equal(defaultAction(30, null), 'pass');                   // a letter: nothing of ours

const prefs = cleanPrefs({
  '046d:408a': { keys: { 190: 'none', 0x249: 'app:characters', 30: 'lock', 1: 'lock', 183: 'shortcut:capture.area', 184: 'run:rm -rf ~', 185: 'app:../../x' } },
  '046d:4082': { keys: { [BTN_SIDE]: 'screenshot.area', [BTN_EXTRA]: 'nav.forward' } },
  bogus: { keys: { 113: 'lock' } },
  '046d:0000': { keys: {} },
});
assert.deepEqual(prefs, {
  '046d:408a': { keys: { 183: 'shortcut:capture.area', 190: 'none', 585: 'app:characters' } },
  '046d:4082': { keys: { 275: 'screenshot.area', 276: 'nav.forward' } },
});
assert.deepEqual(cleanPrefs(null), {});
assert.deepEqual(cleanPrefs([1, 2]), {});
assert.equal(resolveAction(190, '046d:408a', prefs, mxk), 'none');             // the person's choice wins over the profile
assert.equal(resolveAction(0x249, '046d:408a', prefs, mxk), 'app:characters');
assert.equal(resolveAction(0x249, '1234:5678', prefs, null), 'emoji');         // another keyboard: the default
assert.equal(resolveAction(113, '', prefs, null), 'volume.mute');              // no device (on-screen keyboard)
assert.equal(resolveAction(BTN_SIDE, '046d:4082', prefs, null), 'screenshot.area');

// ---- what is kept from apps ----
const claims = claimList(prefs, [{ dev: MX_KEYS, profile: mxk }, { dev: MX_MASTER, profile: matchProfile(PROFILES, MX_MASTER) }]);
assert.deepEqual(claims, [
  { vendor: 0x46d, product: 0x408a, code: 183 }, { vendor: 0x46d, product: 0x408a, code: 190 }, { vendor: 0x46d, product: 0x408a, code: 585 },
  { vendor: 0x46d, product: 0x4082, code: 275 }, { vendor: 0x46d, product: 0x4082, code: 276 },
]);
// with nothing chosen, an MX Keys' F20 (its profile's microphone key) is still kept, and nothing of a mouse's
assert.deepEqual(claimList({}, [{ dev: MX_KEYS, profile: mxk }, { dev: MX_MASTER, profile: matchProfile(PROFILES, MX_MASTER) }]),
  [{ vendor: 0x46d, product: 0x408a, code: 190 }]);
const many = {};
for (let i = 0; i < 40; i++) many[`1111:${String(i).padStart(4, '0')}`] = { keys: { 183: 'lock', 184: 'lock' } };
assert.equal(claimList(cleanPrefs(many)).length, 32 * 2);        // 32 devices kept by cleanPrefs, 64 claims at most
assert.ok(claimList(cleanPrefs(many)).length <= 64);

// ---- what Settings lists ----
const rowsK = deviceKeys(MX_KEYS, mxk, prefs['046d:408a'].keys);
const codesK = rowsK.filter((r) => r.code).map((r) => r.code);
assert.ok(codesK.includes(0x249) && codesK.includes(0x24a) && codesK.includes(190) && codesK.includes(140));
assert.ok(!codesK.includes(248) && !codesK.includes(0x24f));     // in the profile, not declared by this one
assert.ok(codesK.includes(183));                                  // assigned, so listed
assert.ok(rowsK.some((r) => r.info === 'firmware'));
assert.equal(rowsK.find((r) => r.code === 190).id, 'micMute');
assert.equal(rowsK.find((r) => r.code === 190).def, 'mic.mute');
assert.equal(rowsK.find((r) => r.code === 0x249).assigned, 'app:characters');
const rowsM = deviceKeys(MX_MASTER, matchProfile(PROFILES, MX_MASTER), {});
assert.deepEqual(rowsM.filter((r) => r.code).map((r) => r.code), [BTN_SIDE, BTN_EXTRA]);
assert.deepEqual(rowsM.filter((r) => r.info).map((r) => r.id), ['thumbWheel', 'gesture', 'smartShift']);
// without a profile: a keyboard's special keys it declares (no F13–F24), a mouse's extra buttons
const generic = deviceKeys({ ...MX_KEYS, name: 'Some keyboard', product: 1 }, null, {});
assert.ok(generic.some((r) => r.code === 0x249) && !generic.some((r) => r.code === 190) && !generic.some((r) => r.code === BTN_SIDE));
assert.ok(generic.every((r) => SPECIAL_KEYS.has(r.code)));
assert.deepEqual(deviceKeys({ ...MX_MASTER, name: 'Mouse', product: 2 }, null, {}).map((r) => r.code), [BTN_SIDE, BTN_EXTRA, BTN_TASK]);
assert.deepEqual(deviceKeys({ ...MX_MASTER, name: 'Receiver', product: 2 }, null, {}, 'mouse').map((r) => r.code), [BTN_SIDE, BTN_EXTRA, BTN_TASK]);

// ---- the rules ----
for (const a of ACTIONS) assert.ok(validAction(a));
for (const a of ['app:files', 'app:org.example.app', 'shortcut:capture.full', 'shortcut:launcher']) assert.ok(validAction(a));
for (const a of ['', 'run', 'exec:ls', 'app:', 'app:Files', 'app:../x', 'app:a b', 'shortcut:', 'shortcut:1x', 'shortcut:a;b', 'pass', 'default', null, 3, 'x'.repeat(100)])
  assert.ok(!validAction(a), String(a));
for (const c of [113, 140, 158, 183, 190, 194, 248, BTN_SIDE, BTN_EXTRA, BTN_TASK, 0x249, 0x24f, 0x27a]) assert.ok(isAssignable(c), `assignable ${c}`);
for (const c of [0, 1, 2, 14, 15, 28, 29, 30, 42, 56, 57, 59, 88, 100, 103, 111, 117, 125, 126, 127, 0x110, 0x111, 0x112, 0x14a, 0x220, 0x2c0, 0x300, -1, 1.5, '113'])
  assert.ok(!isAssignable(c), `not assignable ${c}`);
assert.ok(isRepeatable('volume.up') && isRepeatable('brightness.down') && !isRepeatable('lock') && !isRepeatable('mic.mute'));
assert.equal(auxCode(3), BTN_SIDE);
assert.equal(auxCode(4), BTN_EXTRA);
assert.equal(auxCode(5), BTN_TASK);
assert.equal(auxCode(0), 0);
// every catalog default is a valid action or 'pass'
for (const [, k] of SPECIAL_KEYS) assert.ok(k.def === 'pass' || validAction(k.def), k.id);

// ---- every name Settings builds from an id has a string, in every complete language (apps/settings/Devices.jsx) ----
for (const lang of ['en', 'es', 'pt', 'fr', 'it']) {
  const cat = JSON.parse(fs.readFileSync(new URL(`../assets/locales/${lang}/settings.json`, import.meta.url), 'utf8'));
  for (const a of ACTIONS) assert.ok(`devices.action.${a}` in cat, `${lang} action ${a}`);
  for (const [, k] of SPECIAL_KEYS) if (!/^f\d+$/.test(k.id)) assert.ok(`devices.key.${k.id}` in cat, `${lang} key ${k.id}`);
  for (const p of PROFILES.profiles) for (const k of p.keys) {
    assert.ok(`devices.key.${k.id}` in cat, `${lang} key ${k.id}`);
    if (k.info) assert.ok(`devices.info.${k.info}` in cat, `${lang} info ${k.info}`);
  }
}

console.log('hiddevice: ok');
