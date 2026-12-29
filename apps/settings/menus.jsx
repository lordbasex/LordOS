// menus.jsx — what each row of Settings' menus says at its end now (menumodel.js has the rows, sdk/settingsmenu.jsx draws
// them): a count, a word, the dot of something in use. Rows with nothing behind them are left out here.
import { useLocale, useStore, handsStatus, permsRev, shareRev, privacySections, useIndicators, createStore, formatNumber } from '@lordos/sdk';
import { MENUS, menuOf, rowNever, rowOf } from './menumodel.js';
import { handsPageOf } from './handspagemodel.js';
import { handsNavDetail } from './HandsPage.jsx';
import { privacyCount } from './Privacy.jsx';
import { privacyExtras } from './privacymodel.js';
import { tint } from './ui.jsx';

// The row used last in each section with no overview of its own, while this Settings window is open (index.jsx forgets it).
export const menuLast = createStore({});

const DEVICE_OF = { camera: 'camera', microphone: 'microphone' };

// → { groups, shown(sub), never(id), label(id) } for a section with a menu, else null. The hooks are the same for every
// section: which one is shown changes without a remount.
export function useSectionMenu(section) {
  const { t: tr } = useLocale();
  const hands = useStore(handsStatus);
  const extras = useStore(privacySections);
  const inUse = useIndicators();
  const last = useStore(menuLast)[section];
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
    rows: g.rows.filter((r) => section !== 'privacy' || ((!r.slot || extras.some((x) => x.row === r.id)) && (r.id !== 'vr' || privacyCount('vr') > 0))).map(say) }));
  if (section === 'privacy') {
    // what another part registered for a row that isn't one of these: a row of its own, in the group it names or at the end
    for (const x of privacyExtras(extras)) {
      const g = groups.find((y) => y.id === x.group) || groups[groups.length - 1];
      g.rows.push({ id: x.id, icon: x.icon, label: x.label ? tr(x.label) : x.id });
    }
  }
  groups = groups.filter((g) => g.rows.length);
  return {
    groups,
    shown: (sub) => rowOf(section, groups, sub, last),
    never: (id) => rowNever(groups, id),
    label: (id) => groups.flatMap((g) => g.rows).find((r) => r.id === id)?.label || '',
  };
}
export const sectionHome = (section) => MENUS[section]?.home || null;
