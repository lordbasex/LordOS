// debian.js — the Debian part of the Store. It reads our own index (lord.pkg, no root;
// server/src/pkg) and makes changes through the administration helper (pkg-update, pkg-install,
// pkg-remove, pkg-upgrade, pkg-install-file). Before changing anything it shows the plan: what is
// installed, upgraded or removed, and how much is downloaded and used. See docs/PACKAGES.md.
import { createElement as h, memo as memoComponent, useCallback, useEffect, useRef, useState } from 'react';
import {
  View, Text, Image, Button, EmptyState, GroupBox, useTheme, useStore, createStore, admin, formatBytes, formatDate,
  refreshApps, launchApp, useLauncherApps, LetterIcon, typeScale, spacing, direction, t, locale, errorText, statusText,
  Markdown, Toggle, fs, LordOSLogo, session, lordosUpdate, restartNeeded, updatePrefs, setUpdatePrefs,
} from '@lordos/sdk';
import { Suggested } from './suggested.js';
import { Card, CardGrid, Facts, Pill, Shelf } from './ui.js';
import { sysPkgKey, snapshotDate, companionsOf, qemuUpdateRisk } from './syspkg.js';
import { AdminRescue, isNotAdmin } from './rescue.js';
import { search } from './search.js';
import { knownSize, ownDescription } from './lordosmodel.js';
import { MoreButton, usePaged, useSteps } from './endless.js';

const available = () => typeof lord.pkg !== 'undefined';
const ready = () => available() && lord.pkg.available();
const lang2 = () => (locale.get().lang || 'en').split('-')[0];

// Shared state: generation (changes when the index or what is installed changes) and the running job.
// A job's progress changes state.job several times a second (pkg.c: a download line every 250 ms, and every line of
// dpkg's output while it unpacks): only Progress reads all of it. Every other part selects what it shows (the
// generation, whether a job runs), so a progress line re-renders the progress box, not the whole Store (#498: a
// 0.8.9 guest's desktop froze while it downloaded its update). No module of the Store subscribes to all of it: they use
// debian.useGen, useBusy and useFailed (0.8.10.3: Installed, the sections' Settings, the suggestions and an AI app's
// page still did, and Installed drew itself again for every line; tests/store_progress_scene.mjs goes through the pages).
const state = createStore({ gen: 0, job: null, msg: null });
const useGen = () => useStore(state, (s) => s.gen);
const useBusy = () => useStore(state, (s) => !!s.job);
const useFailed = () => useStore(state, (s) => !!(s.msg && !s.msg.ok));
const bump = () => state.set((s) => ({ ...s, gen: s.gen + 1 }));
admin.onEvent((text) => {
  // the Store's own job says it just before it ends, and its end reads everything again: once, not twice
  if ((text === 'pkg index' || text === 'pkg changed') && !state.get().job) { bump(); if (text === 'pkg changed') refreshApps(); }
});

// Runs a package action showing its progress ("progress <phase> <done> <total>"). The other LOG
// lines and the final OK are status code lines (server/src/pkg/pkg.c), shown with statusText().
// The lines are gathered and the box changes at most every JOB_MS: dpkg writes hundreds a second and only the last few
// are shown.
const JOB_MS = 250;
function runJob(action, arg, title) {
  state.set((s) => ({ ...s, job: { title, phase: '', done: 0, total: 0, log: [] }, msg: null }));
  let now = null, log = [], timer = null, at = 0;
  const show = () => {
    timer = null;
    at = Date.now();
    const lines = log.map((l) => statusText(l));
    state.set((s) => (s.job ? { ...s, job: { ...s.job, ...now, log: lines } } : s));
  };
  const onLog = (line) => {
    const m = /^progress (\w+) (\d+) (\d+)$/.exec(line);
    if (m) now = { phase: m[1], done: Number(m[2]), total: Number(m[3]) };
    else if (/^plan /.test(line)) return;
    else log = [...log, line].slice(-4);
    if (!timer) timer = setTimeout(show, Math.max(0, JOB_MS - (Date.now() - at)));
  };
  // the job's end: its message and what changed in one state change (one render)
  const end = (msg) => { clearTimeout(timer); state.set((s) => ({ ...s, job: null, msg, gen: s.gen + 1 })); };
  return admin.run(action, arg, onLog).then(
    (ok) => { end({ ok: true, text: statusText(ok) }); refreshApps(); return true; },
    (e) => { end({ ok: false, text: e.message, notAdmin: isNotAdmin(e) }); return false; },
  );
}

// What can be upgraded, resolved once per change (gen) for everything that shows it: the engine compares every installed
// package on lord-server's thread. Asked again after UPGRADES_MS, for what a terminal's apt changed meanwhile.
const UPGRADES_MS = 5000;
let ups = { gen: -1, at: 0, list: [] };
function upgradesNow() {
  const gen = state.get().gen, at = Date.now();
  // while a job runs the list stays as it was: dpkg rewrites its status all along, and each reading drew new rows
  if (ups.gen !== gen || (!state.get().job && (at - ups.at > UPGRADES_MS || at < ups.at))) ups = { gen, at, list: lord.pkg.upgrades() };
  return ups.list;
}

// the Store's root: the updates' count, read again when the generation changes (never on a progress line)
export const useDebian = () => {
  const gen = useGen();
  const upgrades = ready() ? upgradesNow().filter((u) => !u.held) : [];   // the held ones aren't counted (#674)
  return { gen, upgrades };
};

// ---- pieces ----

// A rounded inset box (plan, progress), like GroupBox without rows.
const boxStyle = (th, extra) => ({ padding: spacing.xl, borderRadius: 10, backgroundColor: th.mode === 'dark' ? 'rgba(255,255,255,0.04)' : 'rgba(0,0,0,0.025)',
  border: `1px solid ${th.separator}`, gap: spacing.s, ...extra });

// A key/value row of an info box: the label at the start, the value right-aligned and dim.
const InfoRow = ({ th, label, value }) => h(View, { style: { minHeight: 34, flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingVertical: 4 } },
  h(Text, { style: { fontSize: typeScale.body, color: th.text, whiteSpace: 'nowrap', textAlign: 'start' } }, label),
  h(Text, { style: { flex: 1, minWidth: 0, fontSize: typeScale.body, color: th.textDim, textAlign: 'end', whiteSpace: 'nowrap', overflow: 'hidden' } }, value));

// A section header (13/600, sentence case) above an inset box.
const Header = ({ th, children }) => h(Text, { style: { fontSize: typeScale.body, fontWeight: 600, color: th.text, paddingHorizontal: spacing.xs, marginBottom: 6, textAlign: 'start' } }, children);
const titleStyle = (th) => ({ fontSize: typeScale.largeTitle, fontWeight: 600, color: th.text });

function PkgIcon({ app, name, size = 48 }) {
  const icon = app?.icon || (available() ? lord.pkg.icon(name) : null);
  if (icon) return h(Image, { src: icon, style: { width: size, height: size, objectFit: 'contain' } });
  return h(LetterIcon, { size, name: app?.name || name });
}

// A package's name as the Updates list and the plans show it: LordOS's data packages in words
// (syspkg.js), every other package by its name.
// (0.8.8.9) an i386 package (multiarch: Steam's 32-bit libraries) as "libc6 (32-bit)".
const pkgLabel = (name) => {
  if (name.endsWith(':i386')) return t('store.pkg32', { name: name.slice(0, -5) });
  const k = sysPkgKey(name);
  return k ? t(`${k}.name`) : name;
};
// The line under it: for a data package, what it is and its date (in the user's region when the
// version is a date); otherwise the versions and the package's summary.
function pkgLine(u) {
  const k = sysPkgKey(u.name);
  if (!k) return `${u.from} → ${u.to} · ${u.summary}`;
  const d = snapshotDate(u.to);
  return t(`${k}.summary`, { date: d ? formatDate(d, 'numeric') : u.to });
}

function Progress() {
  const th = useTheme();
  const { job, msg } = useStore(state);
  if (!job && !msg) return null;
  if (!job) {
    return h(View, null,
      h(Text, { style: { fontSize: 12, color: msg.ok ? '#30d158' : '#ff453a', marginBottom: 10, textAlign: 'start' } }, msg.text),
      msg.notAdmin ? h(AdminRescue) : null);
  }
  const f = job.total ? Math.min(1, job.done / job.total) : 0;
  const phase = job.phase ? t(`store.phase.${job.phase}`) : t('store.working');
  return h(View, { style: boxStyle(th, { gap: 6, marginBottom: 4 }) },
    h(Text, { style: { fontSize: 13, fontWeight: 600, color: th.text } }, `${job.title} — ${phase}`),
    h(View, { style: { height: 6, borderRadius: 3, backgroundColor: th.control, direction: 'ltr' } },
      h(View, { style: { width: `${Math.round(f * 100)}%`, height: 6, borderRadius: 3, backgroundColor: th.accent } })),
    job.phase === 'download' && job.total ? h(Text, { style: { fontSize: 11, color: th.textDim } }, `${formatBytes(job.done)} / ${formatBytes(job.total)}`) : null,
    // while dpkg works, a restart leaves packages half done; a download can be cut at no cost
    ['unpack', 'configure', 'driver', 'remove'].includes(job.phase) ? h(Text, { style: { fontSize: 12, fontWeight: 500, color: '#ff9f0a', textAlign: 'start' } }, t('store.job.keepOn')) : null,
    ...job.log.map((l, i) => h(Text, { key: i, style: { fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden' } }, l)));
}

// Summary of a plan: what happens and how much space it takes.
function PlanView({ plan }) {
  const th = useTheme();
  if (!plan.ok) return h(Text, { style: { fontSize: 12, color: '#ff453a' } }, (plan.error && errorText(plan.error)) || t('store.plan.impossible'));
  const by = (a) => plan.items.filter((i) => i.action === a);
  const line = (label, list) => (list.length ? h(Text, { style: { fontSize: 12, color: th.text, lineHeight: 1.4 } },
    `${label}: ${list.slice(0, 14).map((i) => pkgLabel(i.name)).join(', ')}${list.length > 14 ? ` ${t('store.plan.more', { count: list.length - 14 })}` : ''}`) : null);
  const delta = plan.installedDelta;
  return h(View, { style: { gap: 4 } },
    line(t('store.plan.install', { count: by('install').length }), by('install')),
    line(t('store.plan.upgrade', { count: by('upgrade').length }), by('upgrade')),
    line(t('store.plan.remove', { count: by('remove').length }), by('remove')),
    h(Text, { style: { fontSize: 12, color: th.textDim } }, t('store.plan.sizes', {
      download: formatBytes(plan.download), disk: `${delta < 0 ? '−' : '+'}${formatBytes(Math.abs(delta))}`,
    })));
}

// ---- package page ----

// extras: packages installed with it (a catalog app's "with": Steam's steam-libs-i386:i386); withRemove: those
// removed with it, when installed. When the app is installed and some extras are not (a catalog entry that gained
// "with" packages after it was installed: Steam's 32-bit Vulkan drivers), Update installs the missing ones.
// A few Debian packages bring others with them (syspkg.js companionsOf: OBS Studio's plugins and Qt's Wayland plugin).
// look (Apps LordOS's own items, lordospages.js): { icon, title, summary, open, removeBlocked } in place of the package's icon, name
// and summary, and open() for Open once it is installed (a component with no desktop entry of its own).
function Details({ name, look = null, onBack, onRemoved, extras: given = [], withRemove = [] }) {
  const th = useTheme();
  const gen = useGen(), job = useBusy();
  const [plan, setPlan] = useState(null);
  const info = ready() ? lord.pkg.info(name, { lang: lang2() }) : null;
  const extras = [...given, ...companionsOf(name, (p) => !given.includes(p) && !!(ready() && lord.pkg.info(p, {})))];
  useEffect(() => setPlan(null), [name, gen]);
  const launcher = useLauncherApps();
  if (!info) return h(Text, { style: { color: th.textDim } }, t('store.debian.notFound', { name }));
  const app = info.app;
  const isAdmin = admin.available();
  // the matching installed desktop app (for "Open")
  const desk = app && launcher.find((a) => a.kind === 'linux' && (`${a.desktopId}.desktop` === app.id || a.desktopId === app.id));
  const ask = (p) => setPlan(p);
  const canUpgrade = info.upgradable && !info.held;
  const missing = info.installed ? extras.filter((p) => !lord.pkg.info(p, {})?.installed) : [];
  const doInstall = () => {
    const names = info.installed && !canUpgrade ? missing : [name, ...extras];
    ask({ kind: 'install', names, p: lord.pkg.plan({ install: names }) });
  };
  const alsoRemove = withRemove.filter((p) => !!lord.pkg.info(p, {})?.installed);
  const doRemove = () => ask({ kind: 'remove', p: lord.pkg.plan({ remove: [name, ...alsoRemove] }) });
  const confirm = () => {
    const extra = plan.p.items.some((i) => i.action === 'remove' && !i.requested);
    if (plan.kind === 'install') runJob('pkg-install', [...plan.names, ...(extra ? ['--allow-remove'] : [])].join(' '), t('store.job.install', { name: (look && look.title) || app?.name || name }));
    else runJob('pkg-remove', [name, ...alsoRemove, ...(extra ? ['--cascade'] : [])].join(' '), t('store.job.remove', { name: (look && look.title) || app?.name || name })).then((ok) => { if (ok && onRemoved) onRemoved(name); });
    setPlan(null);
  };
  // an Apps LordOS item's package text is English only: left out in other languages (lordosmodel.js, QA RC2-02)
  const desc = look ? ownDescription(info.appDescription || info.description, lang2()) : (info.appDescription || info.description || '').trim();
  const busy = !!job;
  // look.removeBlocked(): why Remove is refused now ('' when it isn't: lordospages.js, Machines while a machine runs)
  const blocked = look && typeof look.removeBlocked === 'function' ? look.removeBlocked() : '';
  const primary = !info.installed
    ? h(Button, { primary: true, label: t('store.install'), disabled: !isAdmin, busy, pending: true, onClick: () => isAdmin && !job && doInstall() })
    : desk ? h(Button, { primary: true, label: t('store.open'), onClick: () => launchApp(desk.id) })
    : look && look.open ? h(Button, { primary: true, label: t('store.open'), onClick: look.open }) : null;
  return h(View, { style: { gap: spacing.xl } },
    onBack ? h(Button, { plain: true, small: true, label: `‹ ${t('store.back')}`, onClick: onBack, style: { alignSelf: 'flex-start', [direction() === 'rtl' ? 'marginRight' : 'marginLeft']: -6 } }) : null,
    h(Progress),
    // header: icon, name, summary and the actions under them (App Store style)
    h(View, { style: { flexDirection: 'row', gap: spacing.l, alignItems: 'flex-start' } },
      h(View, { style: { borderRadius: 22, overflow: 'hidden', boxShadow: '0 6px 14px rgba(0,0,0,0.22)' } }, look && look.icon ? look.icon : h(PkgIcon, { app, name, size: 96 })),
      h(View, { style: { flex: 1, minWidth: 0, gap: spacing.xs } },
        h(Text, { style: { ...titleStyle(th), textAlign: 'start' } }, (look && look.title) || app?.name || name),
        h(Text, { style: { fontSize: typeScale.body, color: th.textDim, lineHeight: 1.35, textAlign: 'start' } }, (look && look.summary) || app?.summary || info.summary),
        h(View, { style: { flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s, marginTop: spacing.s } },
          primary,
          (canUpgrade || missing.length > 0) && h(Button, { label: t('store.upgrade'), disabled: !isAdmin, busy, pending: true, onClick: () => isAdmin && !job && doInstall() }),
          info.installed && !info.essential && h(Button, { label: t('store.remove'), disabled: !isAdmin || !!blocked, busy, pending: true, onClick: () => isAdmin && !job && !blocked && doRemove() }),
          info.installed ? h(Text, { style: { fontSize: typeScale.caption, fontWeight: 500, color: '#30d158', marginLeft: spacing.xs } }, t('store.installedBadge')) : null))),
    !isAdmin && h(Text, { style: { fontSize: typeScale.caption, color: '#ff9f0a', textAlign: 'start' } }, t('store.debian.needAdmin')),
    info.held ? h(HeldLine, { held: [{ name, held: info.held }] }) : null,
    info.installed && blocked ? h(Text, { style: { fontSize: typeScale.caption, color: '#ff9f0a', textAlign: 'start' } }, blocked) : null,
    h(Facts, { items: [
      [t('store.info.version'), info.version],
      [t('store.info.size'), knownSize(info.installedSize) ? formatBytes(info.installedSize) : ''],   // none declared: left out (QA RC2-02)
      [t('store.info.category'), catOf(app || {}) ? t(`store.cat.${catOf(app)}`) : ''],
      [t('store.info.suite'), info.suite ? `Debian ${info.suite}` : ''],
    ] }),
    plan && h(View, { style: boxStyle(th) },
      h(Text, { style: { fontSize: typeScale.headline, fontWeight: 600, color: th.text, textAlign: 'start' } }, t(plan.kind === 'install' ? 'store.plan.titleInstall' : 'store.plan.titleRemove')),
      h(PlanView, { plan: plan.p }),
      h(View, { style: { flexDirection: 'row', gap: spacing.s, justifyContent: 'flex-end', marginTop: spacing.m } },
        h(Button, { label: t('store.cancel'), onClick: () => setPlan(null) }),
        plan.p.ok && h(Button, { primary: true, label: t('store.plan.confirm'), onClick: confirm }))),
    desc ? h(View, null,
      h(Header, { th }, t('store.info.description')),
      h(Text, { style: { fontSize: typeScale.body, color: th.text, lineHeight: 1.45, maxWidth: 620, paddingHorizontal: spacing.xs, textAlign: 'start' } }, desc.slice(0, 1600))) : null,
    h(View, null,
      h(Header, { th }, t('store.info.title')),
      h(GroupBox, null,
        h(InfoRow, { th, label: t('store.info.package'), value: name }),
        info.installed ? h(InfoRow, { th, label: t('store.info.installed'), value: info.installed }) : null,
        info.homepage ? h(InfoRow, { th, label: t('store.info.homepage'), value: info.homepage }) : null)));
}

// ---- app grid ----

// The category a card names: the first of the Store's categories the app is in.
const catOf = (a) => (a.categories || []).find((c) => CATS.includes(c));

// A Debian app's card: Get (the app page and its plan), Open when it is installed and has a window,
// View otherwise.
// memo: a category that grows by a page doesn't draw the cards it already showed again (the items are cached objects)
const DebCard = memoComponent(function DebCard({ a, onOpen }) {
  const launcher = useLauncherApps();
  const app = a.app || a;
  const name = a.package || a.name;
  const desk = a.installed && launcher.find((l) => l.kind === 'linux' && app.id && (`${l.desktopId}.desktop` === app.id || l.desktopId === app.id));
  const cat = catOf(app);
  const action = desk ? h(Pill, { label: t('store.open'), onClick: () => launchApp(desk.id) })
    : h(Pill, { label: a.installed ? t('store.ai.view') : t('store.get'), onClick: () => onOpen(name) });
  return h(Card, { icon: h(PkgIcon, { app, name, size: 56 }), name: app.name || name, tag: 'Debian', kind: cat ? t(`store.cat.${cat}`) : '',
    summary: app.summary || a.summary || '', note: a.size ? formatBytes(a.size) : '', action, onClick: () => onOpen(name) });
});

const Grid = ({ items, onOpen }) => h(CardGrid, null, ...items.map((a) => h(DebCard, { key: `${a.package || a.name}:${a.id || ''}`, a, onOpen })));

// A drawn bag, monochrome, for the Store's empty states.
function StoreGlyph() {
  const th = useTheme();
  const c = th.textDim;
  return h(View, { style: { width: 48, height: 48, marginBottom: 4 } },
    h(View, { style: { position: 'absolute', left: 15, top: 2, width: 18, height: 16, borderRadius: 9, border: `3px solid ${c}` } }),
    h(View, { style: { position: 'absolute', left: 4, top: 12, width: 40, height: 34, borderRadius: 7, backgroundColor: c } }));
}

export const CATS = ['AudioVideo', 'Development', 'Education', 'Game', 'Graphics', 'Network', 'Office', 'Science', 'System', 'Utility'];
// The package index's answers, kept until it (or what is installed) changes (gen) or the language does: each one walks
// the whole index on lord-server's thread and builds thousands of objects, and pages asked again on every render, so
// a hover froze the pointer and the heap grew until the Store was closed (2026-11-20)
// An answer that says the same after a change keeps its objects, so the memoized cards it feeds aren't drawn again.
const memo = new Map();
let memoGen = -1, memoOld = new Map();
function cached(key, fn) {
  const g = state.get().gen;
  if (g !== memoGen) { memoOld = new Map(memo); memo.clear(); memoGen = g; }
  const k = `${lang2()}|${key}`;
  if (!memo.has(k)) {
    if (memo.size > 64) memo.clear();
    let v = fn();
    const old = memoOld.get(k);
    memoOld.delete(k);
    if (old && JSON.stringify(old) === JSON.stringify(v)) v = old;
    memo.set(k, v);
  }
  return memo.get(k);
}
const categoryCounts = () => (ready() ? cached('cats', () => lord.pkg.categories()) : {});

// No index yet (or no engine): say so, with the button that fetches the lists.
function NoIndex() {
  const job = useBusy();
  if (!available()) return h(EmptyState, { mascot: 'confused', title: t('store.debian.unavailable'), style: { minHeight: 360 } });
  return h(View, { style: { gap: 12 } }, h(Progress),
    h(EmptyState, { icon: h(StoreGlyph), title: t('store.debian.noIndexTitle'), hint: t('store.debian.noIndex'), style: { minHeight: 380 },
      action: h(Button, { primary: true, label: t('store.debian.update'), onClick: () => !job && runJob('pkg-update', '', t('store.job.update')) }) }));
}

// Search results: apps as cards, other packages as rows.
function Results({ q, onOpen, more: hasTop, hide = [] }) {
  const th = useTheme();
  // up to the engine's 500 (it was 60, the other packages cut at 30), shown a page at a time as the results are
  // scrolled (endless.js): the apps first, then the other packages; the cards' items are cached (memoized cards)
  const all = cached(`q:${q}`, () => lord.pkg.search(q, { limit: 500, lang: lang2() }).map((r) => (r.app ? { ...r, package: r.name } : r)));
  const res = hide.length ? all.filter((r) => !hide.includes(r.name)) : all;
  const apps = res.filter((r) => r.app), others = res.filter((r) => !r.app);
  const { limit, more } = usePaged(res.length, `q:${q}`);
  const openRef = useRef(onOpen);
  openRef.current = onOpen;
  const open = useCallback((name) => openRef.current(name), []);
  const otherLimit = Math.max(0, limit - apps.length);
  return h(View, { style: { gap: spacing.l } },
    h(Progress),
    apps.length ? h(Shelf, { title: t('store.debian.results', { q }) }, h(Grid, { items: apps.slice(0, limit), onOpen: open })) : null,
    others.length && otherLimit ? h(View, { style: { marginTop: spacing.s } },
      h(Header, { th }, t('store.debian.otherPackages')),
      h(GroupBox, null, ...others.slice(0, otherLimit).map((r) => h(View, { key: r.name, onClick: () => onOpen(r.name),
        style: { flexDirection: 'row', alignItems: 'center', gap: spacing.m, minHeight: 44, paddingVertical: 6 } },
        h(View, { style: { flex: 1, minWidth: 0, gap: 2 } },
          h(Text, { style: { fontSize: typeScale.body, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' } }, r.name),
          h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' } }, r.summary)),
        r.installed ? h(Text, { style: { fontSize: typeScale.caption, fontWeight: 500, color: '#30d158' } }, t('store.installedBadge')) : null,
        h(Text, { style: { fontSize: 15, color: th.textDim } }, direction() === 'rtl' ? '‹' : '›'))))) : null,
    h(MoreButton, { left: res.length - limit, onMore: more }),
    res.length === 0 && !hasTop ? h(EmptyState, { icon: h(StoreGlyph), title: t('store.debian.none'), hint: t('store.debian.noneHint'), style: { minHeight: 300 } }) : null);
}

// Discover: what the page above it brings (`top`: the featured app and the AI shelf; while searching,
// the catalog apps that match), the suggestions for this computer, then a shelf per category with its
// first apps and "See all".
function Discover({ query, onOpen, onCategory, top, hide }) {
  const gen = useGen();
  void gen;
  const q = query.trim();
  const steps = useSteps(CATS.length, `shelves|${q}`, 0, 1);       // the shelves come one by one, after the page's top
  if (!ready()) return h(View, { style: { gap: 26 } }, top, h(NoIndex));
  if (q) return h(View, { style: { gap: 26 } }, top, h(Results, { q, onOpen, more: !!top, hide }));
  const counts = categoryCounts();
  return h(View, { style: { gap: 26 } },
    h(Progress),
    top,
    ...CATS.filter((c) => counts[c]).slice(0, steps).map((c) => h(Shelf, { key: c, title: t(`store.cat.${c}`), more: t('store.seeAll', { count: counts[c] }), onMore: () => onCategory(c) },
      h(Grid, { items: cached(`top:${c}`, () => lord.pkg.apps({ category: c, limit: 4, lang: lang2() })), onOpen }))));
}

// Store → For this computer: the hardware suggestions on their own page.
function SuggestedPage() {
  return h(View, { style: { gap: spacing.l } }, h(Progress), h(Suggested, { deb: { state, runJob, PlanView, boxStyle }, page: true }));
}

// One category: all its apps (the search narrows them).
function Category({ cat, query, onOpen }) {
  const gen = useGen();
  void gen;
  // a page of cards at a time (hundreds of cards redrawn on every change were most of the cost), the next one when the
  // list is scrolled near its end (endless.js)
  const all = ready() ? cached(`cat:${cat}`, () => lord.pkg.apps({ category: cat, limit: 2000, lang: lang2() })) : [];
  const q = query.trim();
  const list = q ? cached(`cat:${cat}:${q}`, () => search(all, q, (a) => ({ names: [a.name, a.package], texts: [a.summary] }))) : all;
  const { limit, more } = usePaged(list.length, `${cat}|${q}`);
  const openRef = useRef(onOpen);
  openRef.current = onOpen;
  const open = useCallback((name) => openRef.current(name), []);
  if (!ready()) return h(NoIndex);
  return h(View, { style: { gap: spacing.l } },
    h(Progress),
    list.length ? h(Grid, { items: list.slice(0, limit), onOpen: open }) : null,
    h(MoreButton, { left: list.length - limit, onMore: more }),
    list.length ? null
      : h(EmptyState, { icon: h(StoreGlyph), title: t('store.debian.none'), hint: t('store.debian.noneHint'), style: { minHeight: 300 } }));
}

// LordOS itself (docs/UPDATES.md): "LordOS <version> is available", its release notes and Update.
function LordOSCard({ up }) {
  const th = useTheme();
  const job = useBusy();
  const [plan, setPlan] = useState(null);
  const [all, setAll] = useState(false);
  const isAdmin = admin.available();
  const notes = (up.notes || '').trim();
  const lines = notes.split('\n');
  const long = lines.length > 14;
  const confirm = () => {
    const extra = plan.items.some((i) => i.action === 'remove' && !i.requested);
    runJob('pkg-install', extra ? 'lordos --allow-remove' : 'lordos', t('store.system.updateJob', { version: up.version }));
    setPlan(null);
  };
  return h(View, { style: boxStyle(th, { gap: spacing.m }) },
    h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: spacing.l } },
      h(LordOSLogo, { size: 56 }),
      h(View, { style: { flex: 1, minWidth: 0, gap: 2 } },
        h(Text, { style: { fontSize: typeScale.title, fontWeight: 600, color: th.text, textAlign: 'start' } }, t('store.system.available', { version: up.version })),
        h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, textAlign: 'start' } },
          t('store.system.availableDetail', { installed: up.installed, size: formatBytes(up.size || 0) }))),
      h(Button, { primary: true, label: t('store.system.update'), disabled: !isAdmin, busy: !!job, pending: true,
        onClick: () => isAdmin && !job && setPlan(lord.pkg.plan({ install: ['lordos'] })) })),
    !isAdmin && h(Text, { style: { fontSize: typeScale.caption, color: '#ff9f0a', textAlign: 'start' } }, t('store.debian.needAdmin')),
    plan && h(View, { style: { gap: spacing.s } },
      h(PlanView, { plan }),
      h(Text, { style: { fontSize: typeScale.caption, color: th.textDim, lineHeight: 1.4, textAlign: 'start' } }, t('store.system.keepWorking')),
      h(View, { style: { flexDirection: 'row', gap: spacing.s, justifyContent: 'flex-end' } },
        h(Button, { label: t('store.cancel'), onClick: () => setPlan(null) }),
        plan.ok && h(Button, { primary: true, label: t('store.system.update'), onClick: confirm }))),
    notes ? h(View, { style: { gap: spacing.xs } },
      h(Hr, { th }),
      h(Text, { style: { fontSize: typeScale.body, fontWeight: 600, color: th.text, textAlign: 'start' } }, t('store.system.whatsNew')),
      h(Markdown, { source: all || !long ? notes : lines.slice(0, 14).join('\n') }),
      long ? h(Button, { plain: true, small: true, label: all ? t('store.system.less') : t('store.system.more'), onClick: () => setAll(!all), style: { alignSelf: 'flex-start' } }) : null)
      : h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, textAlign: 'start' } }, t('store.system.noNotes')));
}

const Hr = ({ th }) => h(View, { style: { height: 1, backgroundColor: th.separator, marginVertical: spacing.xs } });

// "Restart required": an installed update takes effect after a restart. Never restarts on its own.
function RestartCard({ need }) {
  const th = useTheme();
  const [later, setLater] = useState(false);
  if (later) return null;
  const canRestart = typeof session.canPower === 'function' && session.canPower();
  const kernel = need.packages.some((p) => p.startsWith('linux-image'));
  const what = need.packages.includes('lordos') ? t('store.restart.lordos') : kernel ? t('store.restart.kernel') : t('store.restart.other');
  return h(View, { style: boxStyle(th, { flexDirection: 'row', alignItems: 'center', gap: spacing.l, borderColor: th.accent }) },
    h(View, { style: { width: 36, height: 36, borderRadius: 18, backgroundColor: th.accent, alignItems: 'center', justifyContent: 'center' } },
      h(Text, { style: { fontSize: 20, color: '#fff', lineHeight: 36 } }, '⟳')),
    h(View, { style: { flex: 1, minWidth: 0, gap: 2 } },
      h(Text, { style: { fontSize: typeScale.body, fontWeight: 600, color: th.text, textAlign: 'start' } }, t('store.restart.title')),
      h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, lineHeight: 1.4, textAlign: 'start' } },
        `${what} ${canRestart ? t('store.restart.save') : t('store.restart.how')}`)),
    h(Button, { label: t('store.restart.later'), onClick: () => setLater(true) }),
    canRestart ? h(Button, { primary: true, label: t('store.restart.now'), onClick: () => session.restart() }) : null);
}

// memo, by what it shows: hundreds of rows aren't drawn again when a job starts or ends (0.8.10.3)
const UpdateRow = memoComponent(function UpdateRow(u) {
  const th = useTheme();
  return h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 12, paddingVertical: 8 } },
    h(PkgIcon, { name: u.name, size: 32 }),
    h(View, { style: { flex: 1, minWidth: 0, gap: 2 } },
      h(Text, { style: { fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' } }, pkgLabel(u.name)),
      h(Text, { style: { fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' } }, pkgLine(u))),
    h(Text, { style: { fontSize: 11, color: th.textDim } }, formatBytes(u.size)));
});

// An update that was cut short (the computer restarted in the middle of it): packages are unpacked but not configured,
// and no list of updates says so. Update All finishes them first (pkg.c run_plan_action).
function unfinishedNow() {
  try { return ready() && typeof lord.pkg.unfinished === 'function' && lord.pkg.unfinished(); } catch (e) { return false; }
}
function UnfinishedCard() {
  const th = useTheme();
  const isAdmin = admin.available();
  return h(View, { style: boxStyle(th, { flexDirection: 'row', alignItems: 'center', gap: spacing.l, borderColor: '#ff9f0a' }) },
    h(View, { style: { flex: 1, minWidth: 0, gap: 2 } },
      h(Text, { style: { fontSize: typeScale.body, fontWeight: 600, color: th.text, textAlign: 'start' } }, t('store.unfinished.title')),
      h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, lineHeight: 1.4, textAlign: 'start' } }, t('store.unfinished.text'))),
    h(Button, { primary: true, label: t('store.unfinished.finish'), disabled: !isAdmin, onClick: () => isAdmin && !state.get().job && runJob('pkg-upgrade', '', t('store.job.upgrade')) }));
}

function Updates() {
  const th = useTheme();
  const gen = useGen(), job = useBusy();
  const [plan, setPlan] = useState(null);
  const [prefs, setPrefs] = useState(updatePrefs);
  void gen;
  const all = ready() ? upgradesNow() : [];
  const ups = all.filter((u) => !u.held), held = all.filter((u) => u.held);
  const others = ups.filter((u) => u.name !== 'lordos');
  // machines suspended while QEMU itself is updated: their saved sessions may not load in the new build (Machines then
  // offers Resume anyway or Discard saved state)
  let vms = [];
  try { vms = typeof lord.vm !== 'undefined' && typeof lord.vm.list === 'function' ? lord.vm.list() || [] : []; } catch (e) { vms = []; }
  const qemuRisk = qemuUpdateRisk(ups, vms);
  // a full upgrade can list hundreds of packages: a page of rows at a time as the page is scrolled (endless.js)
  const { limit, more } = usePaged(others.length, 'updates');
  if (!ready()) return h(NoIndex);
  const own = lordosUpdate(lang2());
  const need = !job ? restartNeeded() : null;
  const unfinished = !job && unfinishedNow();
  const auto = (on) => { setUpdatePrefs({ autoCheck: on }); setPrefs(updatePrefs()); };
  return h(View, { style: { gap: 12 } },
    h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 8 } },
      h(View, { style: { flex: 1 } }),
      h(Button, { label: t('store.debian.update'), disabled: !!job, onClick: () => !job && runJob('pkg-update', '', t('store.job.update')) }),
      ups.length ? h(Button, { primary: !own?.available, label: t('store.updates.all'), disabled: !!job,
        onClick: () => !job && setPlan(lord.pkg.plan({ upgrade: true })) }) : null),
    h(Progress),
    unfinished ? h(UnfinishedCard) : null,
    need && !unfinished ? h(RestartCard, { need }) : null,
    qemuRisk ? h(View, { style: boxStyle(th) },
      h(Text, { style: { fontSize: typeScale.body, fontWeight: 600, color: th.text, textAlign: 'start' } }, t('store.updates.qemuTitle', { count: qemuRisk })),
      h(Text, { style: { fontSize: typeScale.caption, color: th.textDim, lineHeight: 1.4, textAlign: 'start' } }, t('store.updates.qemuText'))) : null,
    plan && h(View, { style: boxStyle(th) },
      h(PlanView, { plan }),
      h(View, { style: { flexDirection: 'row', gap: 8, justifyContent: 'flex-end', marginTop: 4 } },
        h(Button, { label: t('store.cancel'), onClick: () => setPlan(null) }),
        plan.ok && h(Button, { primary: true, label: t('store.plan.confirm'), onClick: () => {
          const extra = plan.items.some((i) => i.action === 'remove');
          runJob('pkg-upgrade', extra ? '--allow-remove' : '', t('store.job.upgrade')); setPlan(null);
        } }))),
    own?.available ? h(LordOSCard, { up: own }) : null,
    own && !own.available && !ups.length ? h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, textAlign: 'start' } },
      t('store.system.current', { version: own.installed })) : null,
    held.length ? h(HeldLine, { held }) : null,
    ups.length === 0 && !held.length && !unfinished ? h(EmptyState, { mascot: 'celebrate', title: t('store.updates.none'), style: { minHeight: 260 } }) : null,
    others.length ? h(View, { style: { marginTop: spacing.s } },
      h(Header, { th }, t('store.updates.debian', { count: others.length })),
      h(GroupBox, null, ...others.slice(0, limit).map((u) => h(UpdateRow, { key: u.name, name: u.name, from: u.from, to: u.to, summary: u.summary, size: u.size, lang: locale.get().lang }))),
      h(MoreButton, { left: others.length - limit, onMore: more })) : null,
    h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: spacing.m, marginTop: spacing.m, paddingHorizontal: spacing.xs } },
      h(View, { style: { flex: 1, minWidth: 0, gap: 2 } },
        h(Text, { style: { fontSize: typeScale.body, color: th.text, textAlign: 'start' } }, t('store.updates.auto')),
        h(Text, { style: { fontSize: typeScale.caption, color: th.textDim, lineHeight: 1.4, textAlign: 'start' } }, t('store.updates.autoHint'))),
      h(Toggle, { on: prefs.autoCheck, onChange: auto })));
}

// The updates Update all can't do now (#674: a package published before the one it needs, for this kind of computer):
// neither counted nor offered, only this line, with the engine's reason for the first one.
const HELD_NAMES = 6;
export function HeldLine({ held }) {
  const th = useTheme();
  const names = held.slice(0, HELD_NAMES).map((u) => pkgLabel(u.name)).join(', ') + (held.length > HELD_NAMES ? ` ${t('store.plan.more', { count: held.length - HELD_NAMES })}` : '');
  return h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, lineHeight: 1.4, textAlign: 'start' } }, t('store.updates.held', { names, reason: errorText(held[0].held) }));
}

// Sidebar footer: when the list was last checked.
function Status() {
  const th = useTheme();
  useGen();
  if (!ready()) return null;
  const at = lord.pkg.lastUpdate();
  return h(Text, { style: { fontSize: 11, color: th.textDim, lineHeight: 1.35 } },
    at ? t('store.debian.lastUpdate', { date: formatDate(new Date(at * 1000), 'short') }) : '');
}

// Debian package that brings an installed Linux app (for "Remove" in Installed): { name, essential } or
// null. First the index (AppStream names the app's .desktop), then dpkg's own file lists
// (lord.pkg.ownerOfApp: a .deb installed from a file, or an app the index doesn't name, like VLC's).
// Read once per change of the index or of what is installed (state.gen). dpkg's lists are read on one of lord-server's
// workers first (lord.pkg.warmOwnersAsync): over a thousand files, 770 ms of the interface's thread on a slow computer.
// Until they are, what was known before the change is answered (nothing the first time: no Remove for a moment).
let ownersGen = -1, byApp = null, warmGen = -1, warming = false;
const owners = new Map();
const ownersReady = createStore({ n: 0 });
function warmOwners(gen) {
  if (warming) return;
  warming = true;
  let p;
  try { p = fs.workerReply(lord.pkg.warmOwnersAsync()); } catch (e) { p = Promise.resolve(); }
  p.catch(() => null).then(() => { warming = false; warmGen = gen; ownersReady.set((s) => ({ n: s.n + 1 })); });
}
function packageOfApp(a) {
  if (!ready() || !a || a.kind !== 'linux' || !a.desktopId) return null;
  const gen = state.get().gen;
  if (gen !== warmGen && typeof lord.pkg.warmOwnersAsync === 'function') { warmOwners(gen); return owners.get(a.desktopId) || null; }
  if (gen !== ownersGen) { ownersGen = gen; byApp = null; owners.clear(); }
  if (owners.has(a.desktopId)) return owners.get(a.desktopId);
  if (!byApp) {
    byApp = new Map();
    for (const p of lord.pkg.installed({})) if (p.app && p.app.id) byApp.set(p.app.id, p);
  }
  const p = byApp.get(`${a.desktopId}.desktop`) || byApp.get(a.desktopId);
  let r = null;
  if (p) r = { name: p.name, essential: !!p.essential || lord.pkg.info(p.name, {})?.priority === 'required' };
  else if (typeof lord.pkg.ownerOfApp === 'function') {
    try { const o = lord.pkg.ownerOfApp(a.desktopId); r = o && o.name ? { name: o.name, essential: !!o.essential } : null; } catch (e) { r = null; }
  }
  owners.set(a.desktopId, r);
  return r;
}

// The package LordOS itself comes in: a plan that would remove it is never offered.
const LORDOS_PKG = 'lordos';
const removesLordOS = (plan) => !!plan && Array.isArray(plan.items) && plan.items.some((i) => i.action === 'remove' && i.name === LORDOS_PKG);
const refusedPkgs = new Set();          // packages whose removal plan would take LordOS with them (this session)

// Store → Installed: what removing a Linux app's package would do, before doing it (the same plan sheet
// as the package page): Cancel, or Remove; never when the plan removes LordOS itself.
function RemoveSheet({ app, onClose }) {
  const th = useTheme();
  const job = useBusy();
  const owner = packageOfApp(app);
  const [plan] = useState(() => (owner ? lord.pkg.plan({ remove: [owner.name] }) : null));
  if (!owner || !plan) return null;
  const blocked = removesLordOS(plan);
  if (blocked) refusedPkgs.add(owner.name);
  const confirm = () => {
    const extra = plan.items.some((i) => i.action === 'remove' && !i.requested);
    runJob('pkg-remove', extra ? `${owner.name} --cascade` : owner.name, t('store.job.remove', { name: app.name }));
    onClose();
  };
  return h(View, { style: boxStyle(th, { marginTop: spacing.xs }) },
    h(Text, { style: { fontSize: typeScale.headline, fontWeight: 600, color: th.text, textAlign: 'start' } }, t('store.plan.titleRemove')),
    h(Text, { style: { fontSize: typeScale.caption, color: th.textDim, textAlign: 'start' } }, t('store.remove.package', { name: owner.name })),
    blocked ? h(Text, { style: { fontSize: 12, color: '#ff453a', lineHeight: 1.4, textAlign: 'start' } }, t('store.remove.wouldRemoveLordOS'))
      : h(PlanView, { plan }),
    h(View, { style: { flexDirection: 'row', gap: spacing.s, justifyContent: 'flex-end', marginTop: spacing.m } },
      h(Button, { label: t('store.cancel'), onClick: onClose }),
      !blocked && plan.ok ? h(Button, { primary: true, label: t('store.plan.confirm'), disabled: !!job, onClick: () => !job && confirm() }) : null));
}

export const debian = {
  available: ready,
  categoryCounts,
  Details,
  Discover,
  Category,
  SuggestedPage,
  Updates,
  Status,
  // the last job was refused with "not an administrator" (a page that shows the error itself)
  Refused: () => (useStore(state, (s) => !!s.msg?.notAdmin) ? h(AdminRescue) : null),
  installFile: (path) => runJob('pkg-install-file', path, t('store.job.installFile')).then((ok) => { if (!ok) throw new Error(state.get().msg?.text || ''); }),
  // a Linux app a Debian package brought, that may be removed: never an essential or required package,
  // nor one whose removal plan was seen to remove LordOS (RemoveSheet)
  canRemove: (a) => { const o = packageOfApp(a); return !!o && !o.essential && !refusedPkgs.has(o.name) && o.name !== LORDOS_PKG; },
  RemoveSheet,
  Progress,
  PlanView,
  state,
  runJob,
  useGen,
  useBusy,
  useFailed,
  // which package brought each app is known (again): Installed's Remove buttons
  useOwners: () => useStore(ownersReady),
};
