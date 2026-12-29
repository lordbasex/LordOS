// menus.jsx — what each row of Settings' menus says at its end now (menumodel.js has the rows, sdk/settingsmenu.jsx draws
// them): a count, a word, the dot of something in use. Rows with nothing behind them are left out here.
import { useEffect, useState } from 'react';
import { useLocale, useStore, handsStatus, permsRev, shareRev, privacySections, useIndicators, createStore, formatNumber, cloudState, cloudModel, AccountBadge, remote, sshLogin, fileshare, systemInfo, admin } from '@lordos/sdk';
import { MENUS, menuOf, rowNever, rowOf } from './menumodel.js';
import { handsPageOf } from './handspagemodel.js';
import { handsNavDetail } from './HandsPage.jsx';
import { privacyCount } from './Privacy.jsx';
import { privacyExtras } from './privacymodel.js';
import { netRows, isWifiCard } from './Network.jsx';
import { tint } from './ui.jsx';

// The row used last in each section with no overview of its own, while this Settings window is open (index.jsx forgets it).
export const menuLast = createStore({});

// What the rows of Network and Sharing say changes with no notice of its own: read again every two seconds, as their pages do
const LIVE = new Set(['network', 'sharing']);
function useAgain(on) {
  const [, setN] = useState(0);
  useEffect(() => { if (!on) return undefined; const id = setInterval(() => setN((n) => n + 1), 2000); return () => clearInterval(id); }, [on]);
}

// A cloud account's row: its colour, and green, or orange when it needs the person, or grey while it is off
function accountRows(st, tr) {
  const accs = (st && st.accounts) || [];
  return cloudModel.sortAccounts(accs).map((a) => {
    const line = cloudModel.stateLine(a, st.service), off = cloudModel.isOff(a);
    return { id: a.id, badge: <AccountBadge color={cloudModel.accountColor(accs, a.id)} size={18} />, label: a.name, dot: off ? tint.off : line.tone === 'warn' ? tint.warn : tint.ok, say: tr(line.key, line.vars) };
  });
}

const DEVICE_OF = { camera: 'camera', microphone: 'microphone' };

// Sharing: what is on has a green dot, and who is connected, a count. Rows with nothing to set are left out, as their part
// of the page always was: the administrator's sign-in without SSH or for who can't change it, passwords without Samba.
function sharingRows(g, tr) {
  const st = remote.status(), ssh = sshLogin.status(), fsh = fileshare.live();
  const isAdmin = admin.available() && !!systemInfo().admin;
  const on = tr('shell.cc.on');
  const more = {
    access: st.enabled ? { dot: tint.ok, say: on } : {},
    now: st.clients.length ? { detail: formatNumber(st.clients.length, 0), dot: tint.ok } : {},
    login: ssh.enabled ? { dot: tint.ok, say: on } : {},
    folders: fsh.on ? { dot: tint.ok, say: on } : {},
  };
  const there = { root: isAdmin && ssh.installed, folders: fileshare.available(), passwords: fileshare.available() && isAdmin && fsh.installed };
  return g.rows.filter((r) => there[r.id] !== false).map((r) => ({ id: r.id, icon: r.icon, label: tr(r.label), ...more[r.id] }));
}

// → { groups, shown(sub), never(id), label(id) } for a section with a menu, else null. The hooks are the same for every
// section: which one is shown changes without a remount.
export function useSectionMenu(section) {
  const { t: tr } = useLocale();
  const hands = useStore(handsStatus);
  const extras = useStore(privacySections);
  const inUse = useIndicators();
  const last = useStore(menuLast)[section];
  const clouds = useStore(cloudState);
  useAgain(LIVE.has(section));
  useStore(permsRev);
  useStore(shareRev);
  const m = menuOf(section);
  if (!m) return null;
  const say = (r) => {
    const base = { id: r.id, icon: r.icon, label: tr(r.label) };
    if (section === 'ai') {
      const page = handsPageOf(r.id);
      if (!page) return base;
      const detail = handsNavDetail(page, hands, tr);
      return { ...base, detail, dot: page === 'claude' && detail === tr('shell.cc.connected') ? tint.ok : undefined };
    }
    const n = privacyCount(r.id);
    const used = inUse.find((d) => d.kind === DEVICE_OF[r.id]);
    return { ...base, detail: n ? formatNumber(n, 0) : null, dot: used ? tint.warn : undefined, say: used ? tr(`privacy.inUse.${used.kind}`) : undefined };
  };
  let groups = m.groups.map((g) => ({ id: g.id, title: g.title ? tr(g.title) : null, never: !!g.never,
    rows: section === 'cloud' ? (g.id === 'accounts' ? accountRows(clouds, tr) : g.rows.map((r) => ({ id: r.id, icon: r.icon, label: tr(r.label) })))
      : section === 'network' ? netRows(g, tr)
        : section === 'sharing' ? sharingRows(g, tr)
          : g.rows.filter((r) => section !== 'privacy' || ((!r.slot || extras.some((x) => x.row === r.id)) && (r.id !== 'vr' || privacyCount('vr') > 0))).map(say) }));
  if (section === 'privacy') {
    // what another part registered for a row that isn't one of these: a row of its own, in the group it names or at the end
    for (const x of privacyExtras(extras)) {
      const g = groups.find((y) => y.id === x.group) || groups[groups.length - 1];
      g.rows.push({ id: x.id, icon: x.icon, label: x.label ? tr(x.label) : x.id });
    }
  }
  groups = groups.filter((g) => g.rows.length);
  // Network opens on the connection that works, whichever comes first
  const start = last || (section === 'network' ? groups[0]?.rows.find((r) => r.dot === tint.ok)?.id : null);
  return {
    groups,
    // Wi-Fi is one row: a link to its card ("if:wlan0") opens it
    shown: (sub) => rowOf(section, groups, section === 'network' && isWifiCard(sub) ? 'wifi' : sub, start),
    never: (id) => rowNever(groups, id),
    label: (id) => groups.flatMap((g) => g.rows).find((r) => r.id === id)?.label || '',
  };
}
export const sectionHome = (section) => MENUS[section]?.home || null;
