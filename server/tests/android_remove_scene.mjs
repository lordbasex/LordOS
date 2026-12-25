// android_remove_scene.mjs — the scene of `node tests/menubar_test.mjs android_remove_scene.mjs` (0.8.10.3):
// Settings → Android's "Remove My Android Data" and "Remove Android Completely" leave the person's ~/Android folder
// where it is. It holds the protected ~/Android/From LordOS (fsops_protected), so a move to the Trash was always
// refused: the page no longer asks for it, the question says that the folder stays, and nothing about it is shown or
// logged as an error. The real page (apps/settings/Android.jsx) over a stub Android, admin helper and file system, which
// refuses a trash or a move of ~/Android as the real one does and records that it was asked.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { t } from '../../sdk/i18n.js';
import { refreshAndroidSys } from '../../sdk/androidsys.js';
import { AndroidSettings } from '../../apps/settings/Android.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = (s) => [...texts].filter(([id, v]) => v === s && inTree(id)).map(([id]) => id);

// the text's element takes the event
const click = async (textId) => { const id = parents.get(textId); __lordEvent('down', id, 1, 1, 0); __lordEvent('up', id, 1, 1, 0); await flush(); };

const HOME = '/home/scene';
const state = { on: true };
lord.system = { ...(lord.system || {}), info: () => ({ user: 'scene', arch: 'x86_64', admin: true, memTotalKB: 8000000, memAvailableKB: 4000000, cores: 4 }) };
lord.android = { state: () => ({ installed: state.on, images: state.on, running: false, frozen: false, ready: false, memoryMiB: 0, tasks: 0, microg: false, microgSupported: false, mic: false }) };
lord.pkg = { plan: () => ({ ok: true, items: [], download: 0, installedDelta: 0 }) };
const asked = [];
let adminId = 0;
lord.admin = {
  available: () => true,
  request: (action, arg) => {
    const id = ++adminId;
    asked.push(`${action} ${arg}`.trim());
    setTimeout(() => (state.fail ? globalThis.__lordAdmin(id, 'ERR', state.fail) : globalThis.__lordAdmin(id, 'OK', '')), 0);
    return id;
  },
};
// every change to a file or folder is recorded; the ones of ~/Android are refused as fsops_rename refuses them
const touched = [];
const refuse = (what) => (...args) => { touched.push(`${what} ${args.join(' ')}`); throw new Error('fs.protected'); };
lord.fs = new Proxy({ ...(lord.fs || {}), home: () => HOME, stat: (p) => (p === `${HOME}/Android` ? { dir: true, size: 0 } : null),
  trash: refuse('trash'), trashAsync: refuse('trashAsync'), rename: refuse('rename'), remove: refuse('remove'), removeAll: refuse('removeAll'), mkdir: refuse('mkdir') },
{ get: (o, k) => o[k] });
const logged = [];
for (const k of ['log', 'warn', 'error']) { const was = lord[k]; if (typeof was === 'function') lord[k] = (...a) => { logged.push(a.join(' ')); return was.apply(lord, a); }; }
refreshAndroidSys();

// a window with a place for its sheets (the question is a WindowSheet)
function Win() {
  const [host, setHost] = React.useState(null);
  return h(rt.View, { style: { width: 900, height: 700 } },
    h(AppWindowContext.Provider, { value: { id: 'settings-1', args: {}, focused: true, overlayHost: host } }, h(AndroidSettings)), h(rt.View, { ref: setHost }));
}
rt.render(h(Win));
await flush();

for (const [what, button, detail, wanted] of [
  ['my data', 'removeData', 'removeDataDetail', ['android-remove data']],
  ['completely', 'removeAll', 'removeAllDetail', ['android-remove all', 'pkg-remove lordos-bridge-android lordos-android-image']],
]) {
  asked.length = 0; touched.length = 0; logged.length = 0;
  const label = t(`android.settings.${button}`);
  const first = shown(label)[0];
  check(`${what}: the button is there`, !!first);
  await click(first);
  check(`${what}: the question says the folder stays, and what doesn't`, shown(`${t(`android.settings.${detail}`)}\n\n${t('android.settings.removeOwn')}`).length === 1);
  await click(shown(label).find((id) => id !== first));
  check(`${what}: root is asked to remove`, JSON.stringify(asked) === JSON.stringify(wanted), JSON.stringify(asked));
  check(`${what}: ~/Android is never moved, trashed or deleted`, touched.length === 0, JSON.stringify(touched));
  check(`${what}: "Android was removed.", no error shown`, shown(t('android.settings.removed')).length === 1 && ![...texts].some(([id, v]) => /fs\.protected|protected/i.test(v) && inTree(id)));
  check(`${what}: nothing about it logged`, !logged.some((l) => /fs\.protected|~\/Android|\/Android/.test(l)), JSON.stringify(logged));
}

// QA 0.8.10.3 R10: a removal that fails says so beside its buttons (at the page's end it was below the fold), and one
// that succeeded and took the section away says it at the top of what is left
const up = (id) => { const out = []; for (let n = id; n; n = parents.get(n)) out.push(n); return out; };
// a and b share a box that the text c isn't in: the same section of the page
const together = (a, b, c) => { const A = up(a), C = new Set(up(c)); const lca = up(b).find((n) => A.includes(n)); return !!lca && !C.has(lca); };
{
  state.fail = 'sys.programError program=dpkg';
  const all = t('android.settings.removeAll'), button = shown(all)[0];
  await click(button);
  await click(shown(all).find((id) => id !== button));
  const title = shown(t('android.settings.title'))[0], now = shown(all)[0];     // (a button pressed is drawn again)
  const errs = [...texts].filter(([id, v]) => inTree(id) && /programError|dpkg/.test(v)).map(([id]) => id);
  check('a failed removal: one message', errs.length === 1, JSON.stringify(errs.map((id) => texts.get(id))));
  check('a failed removal: said in the buttons\' own section', !!errs[0] && !!title && together(errs[0], now, title));
  state.fail = '';
  await click(now);
  await click(shown(all).find((id) => id !== now));
  state.on = false;
  refreshAndroidSys();
  await flush();
  check('Android gone: "Android was removed." still shown', shown(t('android.settings.removed')).length === 1);
  check('Android gone: its section too', shown(all).length === 0);
}
rt.render(null);
await flush();
process.exit(0);
