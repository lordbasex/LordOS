// dupmodel.js — Duplicate Connection and Duplicate Tab (docs/TERMINAL.md "Duplicate Connection"), the part without a
// screen (pure; server/tests/terminal_dup_test.mjs).
//   dupKind({ info, meta, target, tmux }) → what a tab's pane can be duplicated as:
//     { kind: 'ssh', mux }  its foreground process is an ssh lord-server can open again (term.dupTarget gave target);
//                           mux: that ssh's master answers, so the new tab rides the connection (no new sign-in)
//     { kind: 'local', cwd } a shell of this computer: a new one in the same local folder, with the same profile
//     null                  nothing sensible: a Machines guest's shell, a tmux -CC tab, a closed session, or an ssh
//                           whose destination lord-server won't type (an odd host or user name)
//   dupMenu(d) → the tab menu's items for it, as { id, label (catalog key), note? (catalog key) } and a split submenu
//   sshFallback(profile, target) → 'profile' when no master answers and the tab's profile is the one that opens that
//                           server ("Send text at start" is an ssh naming that host): it opens the same way again, with
//                           its own options (key, jump host); else 'line' (lord-server types ssh [-p] [-l] -- host)
//   dupTitle(base, titles) → "KAMAILIO – 54.233.249.31 (2)": the first free number among the window's tab titles
//   shellItem({ info, meta, tmux }) → the Shell menu's row without asking the master (it is rebuilt often): its label
//                           key and whether it is disabled
//   baseTitle(tab, profile, isDefault) → the title the duplicate inherits: the tab's own, or its profile's name when the
//                           profile isn't the default one; null keeps the new tab's title live (the shell's)

export function dupKind({ info, meta, target, tmux } = {}) {
  if (!info || !info.alive) return null;
  if (info.guest || meta?.guest) return null;                          // a guest's shell never turns into this computer's
  if (tmux || info.tmux || (info.gateway != null && info.gateway > 0)) return null;
  if (info.busy && info.process === 'ssh') return target && target.host ? { kind: 'ssh', mux: !!target.mux } : null;
  return { kind: 'local', cwd: typeof info.cwd === 'string' ? info.cwd : '' };
}

export function dupMenu(d) {
  if (!d) return [];
  const main = d.kind === 'ssh'
    ? { id: 'tab', label: 'terminal.dup.connection', note: d.mux ? null : 'terminal.dup.newLogin' }
    : { id: 'tab', label: 'terminal.action.duplicate', note: null };
  return [main, { id: 'split', label: 'terminal.dup.split', submenu: [
    { id: 'right', label: 'terminal.dup.right' },
    { id: 'below', label: 'terminal.dup.below' },
  ] }];
}

const words = (s) => String(s || '').split(/[\s@]+/).filter(Boolean);

export function sshFallback(profile, target) {
  const first = String(profile?.initialText || '').replace(/\\n/g, '\n').split(/\r?\n/).find((l) => l.trim()) || '';
  if (!target?.host || !/^\s*ssh\s/.test(first)) return 'line';
  return words(first).includes(target.host) ? 'profile' : 'line';
}

export function dupTitle(base, titles = []) {
  const root = String(base || '').replace(/ \(\d+\)$/, '');
  if (!root) return null;
  const taken = new Set(titles);
  for (let n = 2; n < 1000; n++) if (!taken.has(`${root} (${n})`)) return `${root} (${n})`;
  return root;
}

export function baseTitle(tab, profileName, isDefault) {
  if (tab?.title) return tab.title;
  return !isDefault && profileName ? profileName : null;
}

export function shellItem({ info, meta, tmux } = {}) {
  const ssh = !!(info && info.busy && info.process === 'ssh');
  const d = dupKind({ info, meta, target: ssh ? { host: '-', mux: true } : null, tmux });
  return { label: d?.kind === 'ssh' ? 'terminal.dup.connection' : 'terminal.action.duplicate', disabled: !d };
}
