// classic_startmenu_photo_scene.mjs — a scene of tests/classic_startmenu_power_test.mjs (run as its argument): the
// account button at the bottom of Classic's start menu (themes/classic/components/StartMenu.jsx) draws the person's
// photo from Settings → Users (the SDK's useSelfAccount: lord.users.list's entry with self), never another account's,
// and the initials over the account's colour when there is no photo (the accent with no colour either). Over the
// stub `lord` of that test, with lord.users and lord.setProp of its own. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { StartMenu } from '../../themes/classic/components/StartMenu.jsx';
import { makeTheme } from '../../themes/classic/tokens.js';

const { styles, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, got, want) => console.log(got === want ? `ok ${name}` : `FAIL ${name} got ${got}, want ${want}`);

const srcs = new Map();
lord.setProp = (id, k, v) => { if (k === 'src') srcs.set(id, v); };
let users = [];
lord.users = { list: () => ({ users, autologin: '' }) };
lord.system = { info: () => ({ user: 'ana', fullName: 'Ana Pérez' }) };
const live = (id) => styles.has(id) && !removed.has(id);
const shownSrc = () => [...srcs].filter(([id, v]) => live(id) && v).map(([, v]) => v);
const initialsShown = () => [...texts].some(([id, v]) => v === 'AP' && live(id));
// colours reach lord.setStyle as 0xAARRGGBB numbers
const argb = (hex) => (0xff000000 | parseInt(String(hex).slice(1), 16)) >>> 0;
// the round 32 × 32 box of the account button
const avatarBox = () => { for (const [id, s] of styles) if (live(id) && s.width === 32 && s.height === 32 && s.borderRadius === 16) return s; return null; };

enableShellLayers();
const t = makeTheme({ mode: 'light' });
let open = false, rerender = null;
function Scene() {
  const [, set] = React.useState(0);
  rerender = () => set((v) => v + 1);
  return open ? h(StartMenu, { t, box: { left: 100, top: 100, width: 640, height: 700 }, onClose: () => {}, isOnBar: () => false }) : null;
}
rt.render(h(Scene));
await flush();
const reopen = async () => { open = false; rerender(); await flush(); srcs.clear(); open = true; rerender(); await flush(); };

// a photo: drawn, cut round, no initials; another account's photo is never the one shown
users = [{ name: 'bob', full: 'Bob', self: false, image: '/var/lib/lordos/users/bob.png', color: '#f0915a' },
  { name: 'ana', full: 'Ana Pérez', self: true, image: '/var/lib/lordos/users/ana.png', color: '#4cc37a' }];
await reopen();
check('the photo from Settings → Users is drawn', shownSrc().join(','), '/var/lib/lordos/users/ana.png');
check('no initials over the photo', initialsShown(), false);
check('the photo is cut round', avatarBox()?.overflow, 'hidden');
// no photo: the initials over the account's colour
users = [{ name: 'ana', full: 'Ana Pérez', self: true, image: null, color: '#4cc37a' }];
await reopen();
check('without a photo, no picture', shownSrc().length, 0);
check('without a photo, the initials', initialsShown(), true);
check('… over the account\'s colour', avatarBox()?.backgroundColor, argb('#4cc37a'));
// no colour either, or no lord.users at all: the accent, as before
users = [{ name: 'ana', full: 'Ana Pérez', self: true, image: null, color: '' }];
await reopen();
check('without a colour, the accent', avatarBox()?.backgroundColor, argb(t.accent));
lord.users = undefined;
await reopen();
check('without lord.users, the initials', initialsShown(), true);
check('… and no picture', shownSrc().length, 0);
process.exit(0);
