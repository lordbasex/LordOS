// pim_carry_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): a contact and an event being edited across
// a live change of language (the TL-1 follow-up of QA Round 15). Contacts and Calendar run as isolated apps, whose host
// (runtime/app-host.js) remounts the app on a change of language as the theme's LocaleRoot does: the editor closed, and
// what was typed in it was gone. Now both hand it over (wm.setUnsavedWork carry) through the same carryAcrossRemount
// the host calls, and take it back once. Drawn here under the theme's LocaleRoot (the same remount and the same carry).
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { unsavedWorkOf } from '../../sdk/windows.js';
import { LocaleRoot, addressBooks, contacts, calendars, calendarEvents } from '../../sdk/index.js';
import { locale } from '../../sdk/i18n.js';
import Contacts from '../../apps/contacts/index.jsx';
import Calendar from '../../apps/calendar/index.jsx';

const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
globalThis.lord.getLayout = () => [0, 0, 1000, 700];

addressBooks.list = async () => [{ id: 'local', name: 'Local', kind: 'local', count: 0 }];
contacts.list = async () => [];
calendars.list = async () => [{ id: 'home', name: 'Home', color: '#30d158', kind: 'local' }];
calendarEvents.range = async () => [];

const setKey = (k) => { const [lang, region] = k.split('|'); locale.set({ lang, region }); };
const typeText = async (s) => { for (const ch of s) { __lordKey(0, 1, ch, ch, ch, 0); __lordKey(0, 0, ch, '', '', 0); await flush(); } };
const ctrl = async (k) => { __lordKey(0, 1, k, k, k, 2); __lordKey(0, 0, k, '', '', 2); await flush(); };

// one app per run (PIM_APP=contacts|calendar; run_suites.sh runs both): a text field of the first would keep the keys
const APPS = { calendar: ['Calendar', Calendar, 'calendar', 'Dentista'], contacts: ['Contacts', Contacts, 'contacts', 'Ramona'] };
for (const [name, App, WIN, word] of [APPS[process.env.PIM_APP] || APPS.calendar]) {
  setKey('es|ES');
  rt.render(h(LocaleRoot, null, h(rt.View, { style: { width: 1000, height: 700 } },
    h(AppWindowContext.Provider, { value: { id: WIN, args: {}, focused: true } }, h(App)))));
  await flush();
  await ctrl('n');                         // a new contact, a new event: the first field takes the keys
  await typeText(word);
  const hooks = () => unsavedWorkOf(WIN);
  const carried = () => { const c = hooks()?.carry?.(); return c ? JSON.stringify(c) : ''; };
  check(`${name}: typed, unsaved`, !!hooks()?.dirty?.(), carried());
  check(`${name}: typed, the carry holds it`, carried().includes(word), carried());
  setKey('en|US');
  await flush();
  check(`${name}: after the remount, still unsaved`, !!hooks()?.dirty?.(), carried());
  check(`${name}: after the remount, the text is there`, carried().includes(word), carried());
  for (const k of ['es|ES', 'en|US']) { setKey(k); await flush(); }
  check(`${name}: after three remounts, still there`, !!hooks()?.dirty?.() && carried().includes(word), carried());
}
process.exit(0);
