// terminal_dup_test.mjs — Duplicate Connection and Duplicate Tab (apps/terminal/dupmodel.js): which items a tab's menu
// shows for an ssh tab with a live master, one whose master is gone, a local shell and the tabs nothing is duplicated
// for; the fallback to the profile; the titles.
import { dupKind, dupMenu, sshFallback, dupTitle, baseTitle, shellItem } from '../../apps/terminal/dupmodel.js';

let ok = 0, bad = 0;
const eq = (label, got, want) => {
  if (JSON.stringify(got) === JSON.stringify(want)) ok++;
  else { bad++; console.log(`FAIL ${label}: ${JSON.stringify(got)} != ${JSON.stringify(want)}`); }
};

const sshInfo = { alive: true, busy: true, process: 'ssh', cwd: '/home/demo', gateway: 0, tmux: false, guest: false };
const localInfo = { alive: true, busy: false, process: 'bash', cwd: '/home/demo/src', gateway: 0, tmux: false, guest: false };
const live = { host: '54.233.249.31', user: 'root', port: '', mux: true };
const dead = { host: '54.233.249.31', user: 'root', port: '', mux: false };

// what a tab is
eq('ssh with a live master', dupKind({ info: sshInfo, target: live }), { kind: 'ssh', mux: true });
eq('ssh whose master is gone', dupKind({ info: sshInfo, target: dead }), { kind: 'ssh', mux: false });
eq('ssh lord-server will not type again', dupKind({ info: sshInfo, target: null }), null);
eq('a local shell', dupKind({ info: localInfo }), { kind: 'local', cwd: '/home/demo/src' });
eq('a local program running (not ssh)', dupKind({ info: { ...localInfo, busy: true, process: 'htop' } }), { kind: 'local', cwd: '/home/demo/src' });
eq('a local shell ignores a target', dupKind({ info: localInfo, target: live }), { kind: 'local', cwd: '/home/demo/src' });
eq('a closed session', dupKind({ info: { ...localInfo, alive: false } }), null);
eq('no session', dupKind({ info: null }), null);
eq('a guest shell (info)', dupKind({ info: { ...localInfo, guest: true } }), null);
eq('a guest shell (meta)', dupKind({ info: localInfo, meta: { guest: 'Debian' } }), null);
eq('a tmux -CC tab', dupKind({ info: localInfo, tmux: true }), null);
eq('a tmux pane', dupKind({ info: { ...sshInfo, gateway: 3 }, target: live }), null);
eq('a tmux gateway', dupKind({ info: { ...localInfo, tmux: true } }), null);
eq('no cwd known', dupKind({ info: { ...localInfo, cwd: undefined } }), { kind: 'local', cwd: '' });

// the tab menu's items
const ids = (items) => items.map((x) => [x.label, x.note || null, (x.submenu || []).map((s) => s.id)]);
eq('menu: ssh, live master', ids(dupMenu(dupKind({ info: sshInfo, target: live }))),
  [['terminal.dup.connection', null, []], ['terminal.dup.split', null, ['right', 'below']]]);
eq('menu: ssh, master gone (says it signs in again)', ids(dupMenu(dupKind({ info: sshInfo, target: dead }))),
  [['terminal.dup.connection', 'terminal.dup.newLogin', []], ['terminal.dup.split', null, ['right', 'below']]]);
eq('menu: local', ids(dupMenu(dupKind({ info: localInfo }))),
  [['terminal.action.duplicate', null, []], ['terminal.dup.split', null, ['right', 'below']]]);
eq('menu: nothing for a guest', dupMenu(dupKind({ info: { ...localInfo, guest: true } })), []);
eq('menu: nothing for an ssh it cannot read', dupMenu(dupKind({ info: sshInfo, target: null })), []);
eq('menu: the main item opens a tab', dupMenu({ kind: 'ssh', mux: true })[0].id, 'tab');

// the Shell menu's row (no master asked)
eq('shell menu: ssh', shellItem({ info: sshInfo }), { label: 'terminal.dup.connection', disabled: false });
eq('shell menu: local', shellItem({ info: localInfo }), { label: 'terminal.action.duplicate', disabled: false });
eq('shell menu: guest disabled', shellItem({ info: { ...localInfo, guest: true } }), { label: 'terminal.action.duplicate', disabled: true });
eq('shell menu: no session', shellItem({}), { label: 'terminal.action.duplicate', disabled: true });

// with no master: the profile that opens that server, else lord-server's line
eq('fallback: the profile ssh to that host', sshFallback({ initialText: 'ssh root@54.233.249.31' }, dead), 'profile');
eq('fallback: with options', sshFallback({ initialText: 'ssh -i ~/.ssh/kam -p 2222 root@54.233.249.31\nsudo -i' }, dead), 'profile');
eq('fallback: a "\\n" saved before 0.8.8.8', sshFallback({ initialText: 'ssh 54.233.249.31\\nls' }, dead), 'profile');
eq('fallback: another host typed in the tab', sshFallback({ initialText: 'ssh root@10.0.0.9' }, dead), 'line');
eq('fallback: a host that only contains it', sshFallback({ initialText: 'ssh root@154.233.249.31' }, dead), 'line');
eq('fallback: a profile that is not ssh', sshFallback({ initialText: 'cd /srv' }, dead), 'line');
eq('fallback: the default profile', sshFallback({ initialText: '' }, dead), 'line');
eq('fallback: no target', sshFallback({ initialText: 'ssh root@54.233.249.31' }, null), 'line');

// titles
eq('title: first copy', dupTitle('KAMAILIO – 54.233.249.31', ['KAMAILIO – 54.233.249.31']), 'KAMAILIO – 54.233.249.31 (2)');
eq('title: the next free number', dupTitle('KAMAILIO', ['KAMAILIO', 'KAMAILIO (2)', 'KAMAILIO (3)']), 'KAMAILIO (4)');
eq('title: a copy of a copy', dupTitle('KAMAILIO (2)', ['KAMAILIO', 'KAMAILIO (2)']), 'KAMAILIO (3)');
eq('title: a gap is used', dupTitle('KAMAILIO', ['KAMAILIO', 'KAMAILIO (3)']), 'KAMAILIO (2)');
eq('title: none', dupTitle('', []), null);
eq('base: the tab\'s own title', baseTitle({ title: 'prod' }, 'KAMAILIO', false), 'prod');
eq('base: the profile\'s name', baseTitle({ title: null }, 'KAMAILIO', false), 'KAMAILIO');
eq('base: the default profile stays live', baseTitle({ title: null }, 'Default', true), null);

console.log(`terminal-dup-test: ${ok} ok, ${bad} failed`);
if (bad) process.exit(1);
