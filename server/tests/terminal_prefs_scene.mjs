// terminal_prefs_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the Terminal's Preferences
// window with made-up profiles: Other Actions under the list (import, the exports, one per tag), and the Form | Command
// switch over a profile's "send text at start" (apps/terminal/sshform.js): an ssh command shown as fields, a tick that
// writes the command, and a command the form can't show staying text with the reason. Prints "ok <name>" or "FAIL …".
import React from 'react';
import * as rt from '@lordos/runtime';
import { settings } from '@lordos/sdk';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppWindowContext } from '../../sdk/components.jsx';
import { Preferences } from '../../apps/terminal/Preferences.jsx';
import { terminalSettings } from '../../apps/terminal/profiles.js';
import en from '../../assets/locales/en/terminal.json';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'terminal' ? JSON.stringify(en) : shellCatalog(lang, ns));
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = (s) => [...texts].some(([id, x]) => String(x).includes(s) && inTree(id));
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done) => { const l = nodes(s); let n = l[l.length - 1]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const clickFirst = async (s, done) => { let n = nodes(s)[0]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const errs = [];
const ce = console.error;
console.error = (...a) => { errs.push(a.map(String).join(' ').slice(0, 300)); ce(...a); };
const prof = (id) => terminalSettings().profiles.find((x) => x.id === id);

const CMD = 'ssh -o ServerAliveInterval=60 ana@web1.example.com -i ~/.ssh/id_ed25519';
settings.set({ terminal: { defaultProfile: 'web1', profiles: [
  { id: 'web1', name: 'Web 1', tags: ['Clients'], initialText: CMD },
  { id: 'web2', name: 'Web 2', tags: ['Clients'], initialText: 'ssh web2.example.com | tee log' },
  { id: 'loc', name: 'Local' },
] } });
enableShellLayers();
rt.render(h(rt.View, { style: { width: 1100, height: 760 } },
  h(AppWindowContext.Provider, { value: { id: 'terminal#prefs', args: {} } }, h(Preferences, { wid: 'terminal#prefs', onClose() {} }))));
await flush();

check('the three profiles and the tag are listed', shown('Web 1') && shown('Web 2') && shown('Local') && shown('CLIENTS'));
check('Other Actions takes the place of the lone Import button', shown(en['prefs.actions']) && !nodes(en['prefs.importBtn']).length);
await clickText(`⚙ ${en['prefs.actions']} ▾`, () => shown(en['prefs.exp.all']));
check('its menu: import, export all, export selected, by tag', shown(en['prefs.importBtn']) && shown(en['prefs.exp.all'])
  && shown(en['prefs.exp.selected'].replace('{count}', '1')) && shown(en['prefs.exp.byTag']));
check('and what the buttons beside it do', shown(en['prefs.duplicate']) && shown(en['prefs.remove']));
// (a press on a menu row can't be played here: the harness's menu closes on any press, so the export itself is
// covered by terminal_profilexport_test.mjs)

// the switch: Command by default, the text as it is
check('a profile starts in Command mode, with its text', shown(en['prefs.initialText']) && shown(CMD) && !shown(en['prefs.ssh.host']));
check('the switch is there', nodes(en['prefs.start.form']).length > 0 && nodes(en['prefs.start.command']).length > 0);

// → Form: the same command as fields, nothing rewritten
await clickText(en['prefs.start.form'], () => shown(en['prefs.ssh.host']));
check('Form shows the fields', shown(en['prefs.ssh.user']) && shown(en['prefs.ssh.host']) && shown(en['prefs.ssh.auth']) && shown('StrictHostKeyChecking') && shown('ServerAliveCountMax'));
check('with the command’s values', shown('web1.example.com') && shown('ana') && shown('~/.ssh/id_ed25519') && shown('60'));
check('the mode is kept in the profile and the command is untouched', prof('web1').startMode === 'form' && prof('web1').initialText === CMD, JSON.stringify(prof('web1').initialText));
check('no password field anywhere', ![...texts].some(([id, x]) => inTree(id) && /password/i.test(String(x)) && String(x) !== en['prefs.ssh.ask'] && String(x) !== en['prefs.ssh.askNote']));
// a tick writes the command at once
await clickText('StrictHostKeyChecking', () => /StrictHostKeyChecking/.test(prof('web1').initialText));
check('ticking an option saves the command with it', prof('web1').initialText === CMD.replace('ssh -o', 'ssh -o StrictHostKeyChecking=no -o'), prof('web1').initialText);
check('and says what turning the check off means', shown(en['prefs.ssh.strictNote']));
await clickText('StrictHostKeyChecking', () => !/StrictHostKeyChecking/.test(prof('web1').initialText));
check('unticking takes it out again: the command as it was', prof('web1').initialText === CMD, prof('web1').initialText);
// asking for the password drops the key; the note says where a password lives
await clickText(en['prefs.ssh.ask'], () => !/ -i /.test(prof('web1').initialText));
check('Ask for the password: no key in the command', prof('web1').initialText === CMD.replace(' -i ~/.ssh/id_ed25519', ''), prof('web1').initialText);
check('and the note about Passwords', shown(en['prefs.ssh.askNote']));
// back to Command: the text the form wrote
await clickFirst(en['prefs.start.command'], () => shown(en['prefs.initialText']));   // the switch's (the form's last row is labelled Command too)
check('Command shows the text again', shown(en['prefs.initialText']) && prof('web1').startMode === 'command' && !shown(en['prefs.ssh.host']));

// a command the form can't show stays text, and the switch says why
await clickText('Web 2', () => shown('ssh web2.example.com | tee log'));
check('the second profile is shown', shown('ssh web2.example.com | tee log'));
await clickText(en['prefs.start.form'], () => shown(en['prefs.start.why.shell']));
check('Form is refused with the reason', shown(en['prefs.start.cant'].replace('{why}', en['prefs.start.why.shell'])) && !shown(en['prefs.ssh.host']));
check('and nothing was rewritten', prof('web2').initialText === 'ssh web2.example.com | tee log' && prof('web2').startMode !== 'form');

// an empty profile: Form starts empty and writes nothing until there is a host
await clickText('Local', () => !shown('ssh web2.example.com | tee log'));
await clickText(en['prefs.start.form'], () => shown(en['prefs.ssh.host']));
check('an empty profile opens as an empty form', shown(en['prefs.ssh.host']) && prof('loc').startMode === 'form' && !prof('loc').initialText);
await clickText('ServerAliveInterval', () => shown(en['prefs.ssh.bad']));
check('a tick without a host changes nothing yet, and says so', !prof('loc').initialText && shown(en['prefs.ssh.bad']));
console.log('ok scene ran');
check('no React errors', !errs.length, JSON.stringify(errs.slice(0, 2)));
process.exit(0);
