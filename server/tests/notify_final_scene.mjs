// notify_final_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself), GitHub #690: Settings → Notifications as an AI agent
// meets it. What would silence LordOS's own warnings is the person's to press (handsFinal): Change with Deny or None chosen for all
// the apps, its Undo, and the switch and style of the rows those warnings come from; the rest stays as it was. And the page says which
// warnings won't show, with None too, and that Clock's alarms go on. The stub lord has no catalogs: texts are their keys.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { registerAppSkins, settings, configureWindows } from '../../sdk/index.js';
import Settings from '../../apps/settings/index.jsx';
import { enableShellLayers } from '../../sdk/layers.js';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (label) => [...texts].filter(([id, s]) => s === label && inTree(id)).map(([id]) => id);
const shown = (label) => nodes(label).length > 0;
// a text is drawn in its Text node: that is what the pointer is on
const click = async (raw) => { const id = parents.get(raw); if (!id) return; __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const props = new Map();
const realSetProp = lord.setProp;
lord.setProp = (id, k, v) => { props.set(`${id}:${k}`, v); return typeof realSetProp === 'function' ? realSetProp(id, k, v) : undefined; };
const finalAt = (id) => { for (let n = id; n; n = parents.get(n)) if (props.get(`${n}:handsFinal`) === true) return true; return false; };
const below = (top, id) => { for (let n = id; n; n = parents.get(n)) if (n === top) return true; return false; };
const pressText = async (label, k = -1) => { const id = nodes(label).slice(k)[0]; if (id) await click(id); return !!id; };

const errs = [];
const ce = console.error;
console.error = (...a) => { errs.push(a.map(String).join(' ').slice(0, 400)); ce(...a); };
configureWindows({ apps: ['settings', 'store', 'backup', 'clock', 'terminal'].map((id) => ({ id, name: id, system: true, Icon: () => null, Component: () => null })) });
let model = null;
registerAppSkins({ settings: { sidebar: ({ model: m }) => { model = m; return null; }, home: () => null } });
enableShellLayers();
rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: null, args: {} } }, h(Settings))));
await flush();
model.actions.open('notifications');
await flush();

const K = 'prefs.notif.', APPLY = `${K}all.apply`, WARN = `${K}all.offWarn`, ALARMS = `${K}alarms`;
const has = (label) => [...texts].some(([id, s]) => String(s).startsWith(label) && inTree(id));
check('the page is there', shown(`${K}all.title`) && shown(`${K}apps`));
// the row whose label it is: its pop-up, then the option
const choose = async (row, option) => {
  for (let top = nodes(row)[0], i = 0; top && i < 5; i++, top = parents.get(top)) {
    const cur = [...texts].filter(([id]) => inTree(id) && below(top, id)).map(([id]) => id).filter((id) => id !== nodes(row)[0]);
    if (!cur.length) continue;
    await click(cur[0]);
    if (shown(option)) return pressText(option);
  }
  return false;
};
const warned = async (row, option, what, want) => {
  await choose(row, option);
  const ask = shown(APPLY);
  check(`${what}: asked first`, ask);
  check(`${what}: Change is ${want.final ? '' : 'not '}the person's`, ask && finalAt(nodes(APPLY)[0]) === want.final);
  check(`${what}: ${want.final ? 'says' : 'nothing to say of'} the warnings and the alarms`, has(WARN) === want.final && nodes(ALARMS).length === (want.final ? 1 : 0), `${has(WARN)} ${nodes(ALARMS).length}`);
};
await warned(`${K}allow`, 'webapps.perm.deny', 'Deny', { final: true });
await pressText('shell.dialog.cancel');
await warned(`${K}styleLabel`, `${K}style.alert`, 'Alerts', { final: false });
await pressText('shell.dialog.cancel');
await warned(`${K}styleLabel`, `${K}style.none`, 'None', { final: true });
await pressText(APPLY);
check('None: changed, with Undo', shown('shell.edit.undo') && settings.get().notifications?.apps?.settings?.style === 'none', JSON.stringify(settings.get().notifications?.apps));
check('its Undo is the person\'s', finalAt(nodes('shell.edit.undo')[0]));
await pressText('shell.edit.undo');
check('undone', !settings.get().notifications?.apps?.settings, JSON.stringify(settings.get().notifications?.apps));
await choose(`${K}styleLabel`, `${K}style.alert`);
await pressText(APPLY);
check('Alerts: its Undo is not', shown('shell.edit.undo') && !finalAt(nodes('shell.edit.undo')[0]));
await pressText('shell.edit.undo');

// one app's row, open: its switch and its style
const marks = async (name) => {
  const before = nodes(`${K}style.none`).length;
  await pressText(name);
  const ids = nodes(`${K}style.none`);
  const style = ids.length > before ? finalAt(ids[ids.length - 1]) : null;
  const allow = nodes(`${K}allow`).slice(-1)[0];
  // the switch: the node with a mark ('auto' or true) in the row of that label
  let sw = null;
  for (let top = allow, i = 0; top && i < 4 && sw == null; i++, top = parents.get(top)) for (const [k, v] of props) { const [id, p] = k.split(':'); if (p === 'handsFinal' && inTree(+id) && below(top, +id)) { sw = v; break; } }
  const alarms = nodes(ALARMS).length;
  await pressText(name);
  return { style, sw: sw === true, alarms };
};
for (const [id, want] of [['settings', true], ['store', true], ['backup', true], ['clock', false], ['terminal', false]]) {
  const m = await marks(id);
  check(`${id}: its switch and style are ${want ? '' : 'not '}the person's`, m.sw === want && m.style === want, JSON.stringify(m));
  check(`${id}: ${id === 'clock' ? 'says that alarms always sound' : 'nothing about alarms'}`, m.alarms === (id === 'clock' ? 1 : 0), `${m.alarms}`);
}
check('Do Not Disturb says it too', has(`${K}dndFooter ${ALARMS}`));
check('no React errors', !errs.length, JSON.stringify(errs.slice(0, 2)));
process.exit(0);
