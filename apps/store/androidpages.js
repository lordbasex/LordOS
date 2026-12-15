// androidpages.js — the Store's "Android apps" section (LordOS-bridge docs/ANDROID.md §3.1 and §4, mockup 4; the shared
// contract of 2026-12-08): the heading, the banner with the crown, the catalog as cards (each icon in LordOS's native
// format with the green "A" badge), the categories, search, each app's page (its repository's credit, whether it runs
// here, its anti-features said plainly, screenshots, description, version and size, permissions as groups, its source
// code), Install / Open / Update / Remove with their progress, the section's Installed and Settings (the two
// repositories), its rows in Store → Installed and Store → Updates, and the line naming the sources and Google's
// trademark. "Comerciales" (C8, approved 2026-12-08): official vendor APKs from the list LordOS signs, an origin next to
// the two repositories (its chip on the home, its switch in Settings, on by default); its page names the vendor, the host
// the file comes from (as text, never a link), the owner line (whom the name belongs to, never a trademark claim), and whether it needs Google services. State and jobs:
// sdk/androidstore.js over lord.android.store; rules: sdk/androidmodel.js.
//
// Install, Update and Remove call lord.android.store synchronously inside the person's click (lord-server refuses them
// outside a real person's input, and under an agent): never through a `pending` Button or after anything async. Each
// of those controls, and the repository switches, is handsDeny 'never' (the whole Store is person-only already).
import { createElement as h, memo, useEffect, useMemo, useState } from 'react';
import { View, Text, Image, Button, Toggle, GroupBox, useTheme, useStore, androidModel as M, androidState, androidStore as A, androidSys,
  AndroidAppIcon, AndroidBadge, AndroidPlate, formatBytes, formatDate, compareNames, openUrl, typeScale, spacing, t, locale, direction, microgAvailable, wm } from '@lordos/sdk';
import { CardGrid, Facts, Shelf, tint } from './ui.js';
import { ConfirmRemove } from './confirmremove.js';
import { MoreButton, usePaged } from './endless.js';
import { SettingsPage, About as AboutText, Group, Row } from './sectionsettings.js';

// the sidebar's switch: the section is listed when lord.android.store is there (sdk/android.js's source is set)
// (only whether it is there: a job's progress doesn't redraw the whole Store)
export const useAndroid = () => ({ available: useStore(androidState, (s) => s.available) });
// Remove asks first; its Yes is the click that removes, so it is out of an agent's reach at every level
export const RemoveAsk = (props) => h(View, { handsDeny: 'never' }, h(ConfirmRemove, props));

const RED = '#ff453a', ORANGE = '#ff9f0a', GREEN = '#30d158';
const TONE = { ok: GREEN, warn: ORANGE, bad: RED };
// the repositories' own names (not translated); the commercial origin's in the person's language
const REPO_NAME = { fdroid: 'F-Droid', izzyondroid: 'IzzyOnDroid' };
const repoName = (r) => (r === M.COMMERCIAL ? t('android.origin.commercial') : REPO_NAME[r] || r);

const Line = ({ th, color, bold, children, style }) => h(Text, { style: { fontSize: typeScale.callout, color: color || th.textDim, lineHeight: 1.45, textAlign: 'start', fontWeight: bold ? 600 : 400, ...style } }, children);
const Header = ({ th, children, count }) => h(View, { style: { flexDirection: 'row', alignItems: 'baseline', gap: spacing.s, paddingHorizontal: spacing.xs, marginBottom: 6 } },
  h(Text, { style: { fontSize: typeScale.body, fontWeight: 600, color: th.text, textAlign: 'start' } }, children),
  count != null ? h(Text, { style: { fontSize: typeScale.caption, color: th.textDim } }, String(count)) : null);

// ---- the shared pieces ----

const useOn = () => useStore(androidSys, (s) => !!s.installed);
// what actionOf sees as installed for one package (the Store's record, or the launcher's entry)
const useInstalled = (pkg) => useStore(A.state, (s) => (s.record[pkg] ? s.record[pkg] : s.launcher.some((e) => e.pkg === pkg) ? LAUNCHER_ONLY : null));
const LAUNCHER_ONLY = Object.freeze({ versionCode: null });
const useJob = (pkg) => useStore(A.state, (s) => s.jobs[pkg] || null);
// Open waits for Android or for the app's launcher entry (androidstore.js openWhenListed): the button says so
const useOpening = (pkg) => useStore(A.state, (s) => s.opening.includes(pkg));
// the app's one name in the Store: its own label once installed (the launcher entry's), else the catalog's (shownName)
const useName = (pkg, app) => useStore(A.state, (s) => M.shownName(pkg, s.labels, app || s.byId.get(pkg) || null));
// "Installed from <origin>" when the app came from another origin than this row's (androidmodel.js otherOrigin), else ''
const useFromLine = (app) => {
  const from = M.otherOrigin(app, useInstalled(app ? app.id : ''));
  return from ? t('android.action.installedFrom', { origin: repoName(from) }) : '';
};

// An app's icon: the catalog's picture (verified by lord-server, lord.android.store.asset) on LordOS's plate with the
// badge; an installed app without one keeps the launcher's re-encoded icon; else the initial.
// page: an app's page (its icon goes before the cards'); the request is dropped when the icon leaves the screen
export function StoreIcon({ app, pkg = app ? app.id : '', name = app ? app.name : pkg, size = 56, page = false }) {
  const key = app && app.icon ? A.assetKey(app.repo, pkg, 'icon', 0) : null;
  const file = useStore(A.assets, (m) => (key ? m[key] || null : null));
  const exported = useStore(A.state, (s) => s.launcher.some((e) => e.pkg === pkg));
  useEffect(() => (key ? A.requestAsset(app.repo, pkg, 'icon', 0, { page }) : undefined), [key, page]);
  if (!file) return h(AndroidAppIcon, { size, pkg: exported ? pkg : '', name });
  const inner = Math.round(size * 0.76);
  return h(View, { style: { width: size, height: size } },
    h(AndroidPlate, { size, name, legacy: true },
      h(Image, { src: `thumb:${Math.min(256, size * 2)}:${file}`, style: { width: inner, height: inner, objectFit: 'contain' } })),
    h(AndroidBadge, { size }));
}

// The mockup's solid button (Install, Open, Update). onClick runs right here, inside the person's click.
function Solid({ label, onClick, dim, deny }) {
  const th = useTheme();
  const [hover, setHover] = useState(false);
  return h(View, {
    handsDeny: deny || undefined, accessibilityRole: 'button', accessibilityLabel: label, focusable: true,
    onClick: (e) => { e?.stopPropagation?.(); onClick(); },
    onMouseEnter: () => setHover(true), onMouseLeave: () => setHover(false),
    style: { height: 26, paddingHorizontal: 13, borderRadius: 13, alignItems: 'center', justifyContent: 'center', flexShrink: 0,
      backgroundColor: dim ? tint(th.accent, hover ? 0.22 : 0.14) : th.accent, opacity: hover && !dim ? 0.88 : 1 },
  }, h(Text, { style: { fontSize: 12.5, fontWeight: 650, color: dim ? th.accent : '#ffffff', whiteSpace: 'nowrap' } }, label));
}

// A job's progress: its phase in words and a bar that fills from the start side (the right one in right to left: the
// row follows the page's direction, never pinned to left to right).
export function JobBar({ job, compact }) {
  const th = useTheme();
  if (!job) return null;
  const pct = job.phase === 'download' ? job.pct : null;
  const hgt = compact ? 4 : 6;
  return h(View, { style: { gap: 4, width: compact ? 112 : undefined, flexShrink: compact ? 0 : 1 } },
    h(Text, { style: { fontSize: compact ? 11 : typeScale.callout, color: th.textDim, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' } },
      t(M.phaseKey(job.phase), { pct: pct == null ? 0 : pct })),
    h(View, { style: { height: hgt, borderRadius: 3, backgroundColor: th.control, flexDirection: 'row', overflow: 'hidden' } },
      h(View, { style: { width: `${pct == null ? 100 : Math.max(4, pct)}%`, height: hgt, borderRadius: 3, backgroundColor: th.accent, opacity: pct == null ? 0.45 : 1 } })));
}

// The outcome of the last action for pkg ('' for the catalog's), in words.
function Outcome({ pkg, name }) {
  const th = useTheme();
  const msg = useStore(A.state, (s) => (s.msg && s.msg.pkg === pkg ? s.msg : null));
  const shown = useName(pkg, name ? { name } : null);
  if (!msg) return null;
  return h(Line, { th, color: msg.ok ? GREEN : RED }, t(msg.key, { name: shown || pkg, code: msg.code || '' }));
}

// Store → Installed (every app, apps/store/index.jsx): an Android row's own outcome under it (a removal that failed says
// why there: ws235's first Remove ended with an error nobody saw), and above the list the outcome of an app that has no
// row there: "<name> was removed" once its row went away, or a failed install, named (ws237: an install that failed
// because Android was stopped said so only on the app's own page).
export const AndroidRowOutcome = ({ pkg, name }) => h(Outcome, { pkg, name });
export function AndroidListOutcome({ shown }) {
  const th = useTheme();
  const msg = useStore(A.state, (s) => (s.msg && s.msg.pkg && !shown.includes(s.msg.pkg) && (!s.msg.ok ? true : s.msg.key === 'android.done.removed') ? s.msg : null));
  if (!msg) return null;
  const name = A.nameOf(msg.pkg);
  return h(View, { style: { marginBottom: spacing.m, gap: 2 } },
    msg.ok ? null : h(Text, { style: { fontSize: typeScale.callout, fontWeight: 600, color: th.text, textAlign: 'start' } }, name),
    h(Line, { th, color: msg.ok ? GREEN : RED }, t(msg.key, { name, code: msg.code || '' })));
}

// A card's own failure (ws237 e2e: an install that failed because Android was stopped went back to Install without a
// word on the home and the search; only the app's page said why). Its category stays under the name; the reason goes
// under the whole row, at the card's full width and wrapped, never cut (ws239 e2e: in the name's column, between the
// icon and the button, it took five lines and its last one was cut on a narrow card).
function CardFailure({ app }) {
  const msg = useStore(A.state, (s) => (s.msg && !s.msg.ok && s.msg.pkg === app.id ? s.msg : null));
  const name = useName(app.id, app);
  if (!msg) return null;
  const text = t(msg.key, { name, code: msg.code || '' });
  return h(Text, { accessibilityLabel: text, style: { fontSize: 12, lineHeight: 1.3, color: RED, textAlign: 'start', whiteSpace: 'normal' } }, text);
}

// The card's or the page's main control. onAsk: an app with a known vulnerability asks first (on its page; a card
// opens the page instead).
function Action({ app, onAsk, onOpen }) {
  const installed = useInstalled(app.id);
  const job = useJob(app.id);
  const isOn = useOn();
  const opening = useOpening(app.id);
  const act = M.actionOf(app, installed, job, isOn);
  if (act.id === 'busy') return h(JobBar, { job, compact: true });
  if (act.id === 'unavailable') return h(Text, { style: { fontSize: 11.5, color: TONE[M.compatOf(app.compat).tone], textAlign: 'end', maxWidth: 130, numberOfLines: 2, overflow: 'hidden' } }, t(act.key));
  if (act.id === 'turn-on') return h(Solid, { label: t(act.key), dim: true, onClick: A.openSettings });
  // 'other': installed from another origin (its line is under the card's name or on the page): Open only
  if ((act.id === 'open' || act.id === 'other') && opening) return h(Solid, { label: t('android.action.opening'), dim: true, onClick: () => {} });
  if (act.id === 'open' || act.id === 'other') return h(Solid, { label: t(act.key), onClick: () => A.open(app.id) });
  // install or update: the native call inside this click (an update from the origin the app came from)
  const target = act.id === 'update' ? M.updateTarget(app, installed) || app : app;
  const run = () => {
    if (M.needsConfirm(target)) { if (onAsk) onAsk(); else if (onOpen) onOpen(app.id); return; }
    A.install(target);
  };
  return h(Solid, { label: t(act.key), deny: 'never', onClick: run });
}

// A card as in the mockup: the icon, the name, its category, the button at the end.
export const AndroidCard = memo(function AndroidCard({ app, names, onOpen }) {
  const th = useTheme();
  const [hover, setHover] = useState(false);
  const from = useFromLine(app);
  const name = useName(app.id, app);
  const cat = from || (app.category ? (names[app.category] || app.category) : '');
  return h(View, {
    onClick: () => onOpen(app.id), onMouseEnter: () => setHover(true), onMouseLeave: () => setHover(false),
    style: { flexGrow: 1, flexBasis: 250, minWidth: 220, flexShrink: 0, minHeight: 80, paddingHorizontal: 14, paddingVertical: 12, borderRadius: 12,
      justifyContent: 'center', gap: 8, backgroundColor: hover ? th.hover : th.mode === 'dark' ? 'rgba(255,255,255,0.045)' : 'rgba(0,0,0,0.025)',
      border: `1px solid ${th.separator}` },
  },
  h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 12 } },
    h(StoreIcon, { app, name, size: 52 }),
    h(View, { style: { flex: 1, minWidth: 0, gap: 2 } },
      h(Text, { style: { fontSize: 14, fontWeight: 650, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' } }, name),
      cat ? h(Text, { style: { fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' } }, cat) : null),
    h(Action, { app, onOpen })),
  h(CardFailure, { app }));
});

function Banner() {
  const rtl = direction() === 'rtl';
  return h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: spacing.xl, paddingHorizontal: 30, paddingVertical: spacing.xl, borderRadius: 14, minHeight: 150,
    background: `linear-gradient(${rtl ? 270 : 90}deg, #1e7bf2, #6a3fe0)` } },
  h(Image, { src: 'asset:icons/lordos-crown-512.png', style: { width: 86, height: 86, objectFit: 'contain' } }),
  h(View, { style: { flex: 1, minWidth: 0, gap: 6 } },
    h(Text, { style: { fontSize: 20, fontWeight: 700, color: '#ffffff', textAlign: 'start' } }, t('store.android.bannerTitle')),
    h(Text, { style: { fontSize: typeScale.body, color: 'rgba(255,255,255,0.88)', textAlign: 'start' } }, t('store.android.bannerBody'))));
}

// The line under the section: the sources and Google's trademark (mockup 4)
export function SourcesLine() {
  const th = useTheme();
  return h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, textAlign: 'start', lineHeight: 1.45, marginTop: spacing.l } }, t('store.android.sources'));
}

// Android isn't turned on: the catalog can be looked at, and Settings → Android is where its switch is.
function OffNotice() {
  const th = useTheme();
  if (!useOn()) {
    return h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: spacing.m, padding: spacing.l, borderRadius: 12, border: `1px solid ${tint(th.accent, 0.35)}`, backgroundColor: tint(th.accent, 0.08) } },
      h(View, { style: { flex: 1, minWidth: 0, gap: 2 } },
        h(Text, { style: { fontSize: typeScale.body, fontWeight: 600, color: th.text, textAlign: 'start' } }, t('android.store.offTitle')),
        h(Line, { th }, t('android.store.offBody'))),
      h(Button, { small: true, primary: true, label: t('android.store.openSettings'), onClick: A.openSettings }));
  }
  return null;
}

// The section's data, read once per change: the cards (one per package), the categories in the order of their names.
// names: each category's name in the person's language (androidmodel.js categoryName: the index's, else LordOS's own)
const ownText = (k) => { const s = t(k); return s && s !== k ? s : ''; };
export function useAndroidData() {
  const list = useStore(A.state, (s) => s.list);
  const raw = useStore(A.state, (s) => s.names);
  const lang = useStore(locale, (l) => l.lang);
  const loaded = useStore(A.state, (s) => s.loaded);
  const counts = useMemo(() => M.categoryCounts(list), [list]);
  const names = useMemo(() => M.categoryNames(raw, Object.keys(counts), lang, ownText), [raw, counts, lang]);
  const cats = useMemo(() => M.categoryOrder(counts, names, compareNames), [counts, names]);
  return { list, names, loaded, counts, cats };
}
// how many installed Android apps have an update (the Store's Updates badge)
export function useAndroidUpdateCount() {
  const list = useStore(A.state, (s) => s.list);
  const record = useStore(A.state, (s) => s.record);
  return useMemo(() => M.updatesOf(list, record).length, [list, record]);
}
// how many Android apps are installed (the section's Installed)
export function useAndroidMine() {
  const record = useStore(A.state, (s) => s.record);
  const launcher = useStore(A.state, (s) => s.launcher);
  return useMemo(() => M.installedRows(record, launcher, null).length, [record, launcher]);
}
export const loadAndroid = (o) => A.load(o);
// the person's Refresh: the catalogs, and the commercial apps' vendors asked for their latest version
export const refreshAndroidCatalog = () => A.refresh({ updates: true });
export const useAndroidRefreshing = () => useStore(A.state, (s) => !!s.refreshing);

// ---- the section's page ----

// query: the Store's search box; cat: a category (its second column); onOpen(pkg): the app's page.
// The origins' chips (All · F-Droid · IzzyOnDroid · Vendor apps): only the origins that have apps, and only when there is
// more than one
function OriginChips({ list, origin, onOrigin }) {
  const th = useTheme();
  const counts = useMemo(() => M.originCounts(list), [list]);
  const ids = M.REPOS.filter((r) => counts[r] > 0);
  if (ids.length < 2) return null;
  const chip = (id, label, n) => h(View, {
    key: id || 'all', onClick: () => onOrigin(id), accessibilityRole: 'button', accessibilityLabel: label, focusable: true,
    style: { height: 28, paddingHorizontal: 12, borderRadius: 14, flexDirection: 'row', alignItems: 'center', gap: 6,
      backgroundColor: origin === id ? th.accent : th.hover },
  }, h(Text, { style: { fontSize: 12, fontWeight: 600, color: origin === id ? '#ffffff' : th.text, whiteSpace: 'nowrap' } }, label),
  n != null ? h(Text, { style: { fontSize: 11, color: origin === id ? 'rgba(255,255,255,0.8)' : th.textDim } }, String(n)) : null);
  return h(View, { style: { flexDirection: 'row', flexWrap: 'wrap', gap: 6 } },
    chip(null, t('android.store.originAll'), list.length), ...ids.map((r) => chip(r, repoName(r), counts[r])));
}

export function AndroidPage({ query = '', cat = null, onOpen, onCategory = () => {} }) {
  const th = useTheme();
  const { list: all, names, loaded, counts, cats } = useAndroidData();
  const refreshing = useAndroidRefreshing();
  const [origin, setOrigin] = useState(null);
  useEffect(() => { A.load(); }, []);
  // under a chip each card is that origin's own row (an app in two origins installs from the one chosen)
  const list = useMemo(() => M.originRows(all, origin), [all, origin]);
  const q = String(query || '').trim();
  const mode = q ? 'search' : cat ? 'cat' : 'home';
  const shown = useMemo(() => M.rankSearch(M.byName(M.searchApps(M.inCategory(list, mode === 'home' ? null : cat), q), compareNames), q), [list, q, cat, mode]);
  const recent = useMemo(() => (mode === 'home' ? M.recentlyUpdated(list, 6) : []), [list, mode]);
  const { limit, more } = usePaged(shown.length, `android|${q}|${cat}`);
  return h(View, { style: { gap: spacing.xl } },
    mode === 'home' ? h(View, { style: { gap: 4 } },
      h(Text, { style: { fontSize: 26, fontWeight: 700, color: th.text, textAlign: 'start' } }, t('store.src.android')),
      h(Text, { style: { fontSize: typeScale.body, color: th.textDim, textAlign: 'start' } }, t('store.android.subtitle'))) : null,
    mode === 'home' ? h(Banner) : null,
    mode === 'home' ? h(OriginChips, { list: all, origin, onOrigin: setOrigin }) : null,
    h(OffNotice),
    h(Outcome, { pkg: '' }),
    !loaded || (refreshing && !list.length) ? h(Line, { th }, t('android.store.loading')) : null,
    mode === 'home' && recent.length ? h(Shelf, { title: t('android.store.recent') },
      h(CardGrid, null, ...recent.map((a) => h(AndroidCard, { key: a.id, app: a, names, onOpen })))) : null,
    mode === 'home' && cats.length && !origin ? h(Shelf, { title: t('android.store.categories') },
      h(View, { style: { flexDirection: 'row', flexWrap: 'wrap', gap: 6 } }, ...cats.map((c) => h(View, {
        key: c, onClick: () => onCategory(c),
        style: { height: 28, paddingHorizontal: 12, borderRadius: 14, flexDirection: 'row', alignItems: 'center', gap: 6, backgroundColor: th.hover },
      }, h(Text, { style: { fontSize: 12, fontWeight: 600, color: th.text, whiteSpace: 'nowrap' } }, names[c] || c),
      h(Text, { style: { fontSize: 11, color: th.textDim } }, String(counts[c])))))) : null,
    loaded && list.length ? h(View, null,
      h(Header, { th, count: shown.length }, mode === 'search' ? t('android.store.results') : mode === 'cat' ? (names[cat] || cat) : t('android.store.all')),
      shown.length ? h(CardGrid, null, ...shown.slice(0, limit).map((a) => h(AndroidCard, { key: a.id, app: a, names, onOpen })))
        : h(Line, { th }, t('store.android.empty')),
      h(MoreButton, { left: shown.length - limit, onMore: more })) : null,
    h(SourcesLine));
}

// Discover's search: the Android apps that match, as their own shelf (once the catalog was read).
export function AndroidResults({ query, onOpen, onMore }) {
  const { list, names, loaded } = useAndroidData();
  const hits = useMemo(() => (loaded ? M.rankSearch(M.searchApps(list, query), query) : []), [list, query, loaded]);
  if (!hits.length) return null;
  return h(Shelf, { title: t('store.src.android'), more: t('store.seeAll', { count: hits.length }), onMore },
    h(CardGrid, null, ...hits.slice(0, 6).map((a) => h(AndroidCard, { key: a.id, app: a, names, onOpen }))));
}
export const androidHits = (query) => (String(query || '').trim() ? M.searchApps(A.state.get().list, query).length : 0);

// ---- an app's page ----

function Screenshots({ app }) {
  const th = useTheme();
  const n = useMemo(() => A.screenshots(app.repo, app.id), [app.repo, app.id]);
  if (!n) return null;
  return h(View, null,
    h(Header, { th }, t('android.store.screenshots')),
    h(View, { style: { flexDirection: 'row', gap: spacing.m, flexWrap: 'wrap' } },
      ...Array.from({ length: n }, (_, i) => h(Shot, { key: i, app, n: i }))));
}
function Shot({ app, n }) {
  const th = useTheme();
  const key = A.assetKey(app.repo, app.id, 'shot', n);
  const file = useStore(A.assets, (m) => m[key]);
  useEffect(() => A.requestAsset(app.repo, app.id, 'shot', n, { page: true }), [key]);
  if (file === '') return null;
  return h(View, { style: { width: 150, height: 300, borderRadius: 10, overflow: 'hidden', backgroundColor: th.control, alignItems: 'center', justifyContent: 'center' } },
    file ? h(Image, { src: `thumb:600:${file}`, style: { width: 150, height: 300, objectFit: 'contain' } }) : null);
}

function Description({ app }) {
  const th = useTheme();
  const text = useMemo(() => A.description(app.repo, app.id), [app.repo, app.id]);
  const blocks = M.descriptionBlocks(text);
  if (!blocks.length) return null;
  return h(View, null,
    h(Header, { th }, t('android.store.about')),
    h(View, { style: { gap: spacing.s, paddingHorizontal: spacing.xs } }, ...blocks.map((b, i) => (b.kind === 'list'
      ? h(View, { key: i, style: { gap: 2 } }, ...b.items.map((x, k) => h(Text, { key: k, style: { fontSize: typeScale.body, color: th.text, lineHeight: 1.45, textAlign: 'start' } }, `• ${x}`)))
      : h(Text, { key: i, style: { fontSize: typeScale.body, color: th.text, lineHeight: 1.45, textAlign: 'start' } }, b.text)))));
}

// The repository's anti-features, said plainly: what the app does that a person may not want
function Warnings({ app }) {
  const th = useTheme();
  const rows = M.antiFeatureRows(app.anti);
  if (!rows.length) return null;
  return h(View, null,
    h(Header, { th }, t('android.store.warnings')),
    h(GroupBox, null, ...rows.map((r) => h(View, { key: r.id, style: { flexDirection: 'row', gap: spacing.m, paddingVertical: spacing.s + 2, alignItems: 'center' } },
      h(Text, { style: { fontSize: 14, color: r.danger ? RED : ORANGE, width: 18, textAlign: 'center' } }, '⚠'),
      h(Text, { style: { flex: 1, minWidth: 0, fontSize: typeScale.body, color: r.danger ? RED : th.text, lineHeight: 1.4, textAlign: 'start' } }, t(r.key))))));
}

function Permissions({ app }) {
  const th = useTheme();
  // (QA Round 9 ST-1) no group: the permissions themselves (named), so the box never shows a bare "and 1 more"
  const p = M.permissionGroups(app.permissions, app.id);
  const chip = (key, label, ltr) => h(View, { key, style: { height: 24, paddingHorizontal: 10, borderRadius: 12, justifyContent: 'center', backgroundColor: th.hover } },
    h(Text, { style: { fontSize: 12, color: th.text, whiteSpace: 'nowrap', ...(ltr ? { direction: 'ltr' } : null) } }, label));
  return h(View, null,
    h(Header, { th }, t('android.store.permissions')),
    h(GroupBox, null, p.groups.length || p.named.length || p.other
      ? h(View, { style: { flexDirection: 'row', flexWrap: 'wrap', gap: 6, paddingVertical: spacing.s + 2 } },
        ...p.groups.map((g) => chip(g.id, t(g.key), false)),
        ...p.named.map((n) => (n.key ? chip(n.id, t(n.key), false) : chip(n.id, n.text, true))),
        p.other ? h(View, { style: { height: 24, justifyContent: 'center' } }, h(Text, { style: { fontSize: 12, color: th.textDim, whiteSpace: 'nowrap' } }, t('android.perm.more', { n: p.other }))) : null)
      : h(View, { style: { paddingVertical: spacing.s + 2 } }, h(Line, { th, color: th.text }, t('android.perm.none')))));
}

// A commercial app's own lines: the vendor, where the file comes from (the host as text, never a link), the owner line
function CommercialAbout({ app }) {
  const th = useTheme();
  const lines = M.commercialLines(app);
  if (!lines.length) return null;
  const sha = app.commercial.installedSha;
  return h(View, { style: { gap: 4, paddingHorizontal: spacing.xs } },
    ...lines.map((l, i) => h(Text, { key: l.key, style: { fontSize: i === 0 ? typeScale.body : typeScale.callout, fontWeight: i === 0 ? 600 : 400,
      color: i === 0 ? th.text : th.textDim, lineHeight: 1.45, textAlign: 'start' } }, t(l.key, l.vars))),
    // the installed file's SHA-256 (and its host), so a person can compare what they got (LordOS can't audit what was served)
    sha ? h(Text, { style: { fontSize: typeScale.caption, color: th.textDim, textAlign: 'start', lineHeight: 1.4 } }, t('android.comm.installedSha', { host: app.commercial.installedHost || app.commercial.host })) : null,
    sha ? h(Text, { style: { fontSize: typeScale.caption, color: th.textDim, direction: 'ltr', textAlign: 'start', fontFamily: 'monospace' } }, sha) : null);
}

export function AndroidDetail({ id }) {
  const th = useTheme();
  const app = useStore(A.state, (s) => s.byId.get(id) || null);
  const loaded = useStore(A.state, (s) => s.loaded);
  const record = useStore(A.state, (s) => s.record[id] || null);
  const exported = useStore(A.state, (s) => s.launcher.find((e) => e.pkg === id) || null);
  const job = useJob(id);
  const from = useFromLine(app);
  const shown = useName(id, app || (exported ? { name: exported.name } : null));
  const [asking, setAsking] = useState(null);           // 'remove' | 'vuln'
  useEffect(() => { A.load(); }, []);
  useEffect(() => setAsking(null), [id]);
  if (!app) {
    if (!loaded) return h(Line, { th }, t('android.store.loading'));
    // installed, but not in a catalog that is on: its name, Open and (the Store's own) Remove
    if (!record && !exported) return h(Line, { th }, t('android.store.gone'));
  }
  const name = shown || id;
  const busy = !!job;
  const comm = M.isCommercial(app);
  const credit = app ? [t(`android.store.from.${app.repo}`), ...(app.alsoIn || []).map((r) => t('android.store.alsoIn', { repo: repoName(r) }))] : [];
  const by = app && !comm ? [app.author, app.license].filter(Boolean) : [];
  const gms = M.gmsBadge(app, !!androidSys.get().microg);
  const ver = M.commercialVersion(app);
  const compat = app ? M.compatOf(app.compat) : null;
  const src = app ? M.sourceLink(app.source) : null;
  const canRemove = M.removable(id, record ? { [id]: record } : null);
  return h(View, { style: { gap: spacing.xl } },
    h(View, { style: { flexDirection: 'row', gap: spacing.l, alignItems: 'center' } },
      h(StoreIcon, { app, pkg: id, name, size: 96, page: true }),
      h(View, { style: { flex: 1, minWidth: 0, gap: 4 } },
        h(Text, { style: { fontSize: typeScale.largeTitle, fontWeight: 600, color: th.text, textAlign: 'start' } }, name),
        app && app.summary ? h(Text, { style: { fontSize: typeScale.callout, color: th.textDim, lineHeight: 1.4, textAlign: 'start' } }, app.summary) : null,
        by.length || credit.length ? h(Text, { style: { fontSize: typeScale.caption, color: th.textDim, textAlign: 'start' } }, [...by, ...credit].join(' · ')) : null,
        compat && !comm ? h(Text, { style: { fontSize: typeScale.caption, fontWeight: 600, color: TONE[compat.tone], textAlign: 'start' } }, t(compat.key)) : null,
        gms ? h(Text, { style: { fontSize: typeScale.caption, fontWeight: 600, color: TONE[gms.tone], textAlign: 'start' } }, t(gms.key)) : null,
        from ? h(Text, { style: { fontSize: typeScale.caption, color: th.textDim, textAlign: 'start' } }, from) : null),
      h(View, { style: { flexDirection: 'row', gap: spacing.s, alignItems: 'center' } },
        canRemove && !busy ? h(Button, { label: t('store.remove'), handsDeny: 'never', onClick: () => setAsking(asking === 'remove' ? null : 'remove') }) : null,
        app ? h(Action, { app, onAsk: () => setAsking('vuln') })
          : exported ? h(Solid, { label: t('android.action.open'), onClick: () => A.open(id) }) : null)),
    // Remove asks first; its Yes is the person's click, and the removal starts inside it
    asking === 'remove' && canRemove && !busy ? h(RemoveAsk, { name, onNo: () => setAsking(null), onYes: () => { setAsking(null); A.remove(id); } }) : null,
    asking === 'vuln' && app && !busy ? h(View, { handsDeny: 'never', style: { flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingVertical: spacing.xs } },
      h(Text, { style: { flex: 1, minWidth: 0, fontSize: typeScale.callout, fontWeight: 600, color: RED, textAlign: 'start' } }, t('android.store.knownVulnAsk')),
      h(Button, { small: true, label: t('store.cancel'), onClick: () => setAsking(null) }),
      h(Button, { small: true, destructive: true, primary: true, handsDeny: 'never', label: t('android.store.installAnyway'), onClick: () => { setAsking(null); A.install(app); } })) : null,
    busy ? h(JobBar, { job }) : h(Outcome, { pkg: id, name }),
    comm ? h(CommercialAbout, { app }) : null,
    app && !comm ? h(Warnings, { app }) : null,
    app && !comm ? h(Screenshots, { app }) : null,
    app && !comm ? h(Description, { app }) : null,
    app && !comm ? h(Facts, { items: [
      [t('android.store.version'), app.versionName],
      [t('android.store.size'), app.size ? formatBytes(app.size) : ''],
      [t('android.store.license'), app.license],
    ] }) : null,
    comm ? h(Facts, { items: [[t('android.store.version'), ver ? t(ver.key, ver.vars) : '']] }) : null,
    app && !comm ? h(Permissions, { app }) : null,
    src ? h(View, { style: { flexDirection: 'row' } },
      h(Button, { plain: true, small: true, icon: '↗', label: t('android.store.source'), accessibilityLabel: t('android.store.sourceTitle', { url: src }), onClick: () => openUrl(src) })) : null,
    h(Text, { style: { fontSize: typeScale.caption, color: th.textDim, direction: 'ltr', textAlign: 'start' } }, id),
    h(SourcesLine));
}

// ---- Installed, Updates, Settings ----

// One installed app's row: its icon, name, version (or where it came from), and Remove / Update / Open.
export function AndroidRow({ row, onOpen, size = 40 }) {
  const th = useTheme();
  const job = useJob(row.pkg);
  const opening = useOpening(row.pkg);
  const [asking, setAsking] = useState(false);
  const busy = !!job;
  if (asking && row.removable && !busy) return h(RemoveAsk, { name: row.name, onNo: () => setAsking(false), onYes: () => { setAsking(false); A.remove(row.pkg); } });
  const version = row.store ? M.versionLabel(row.app, row.versionCode) : '';
  const detail = !row.store ? t('android.store.notFromStore')
    : [version ? t('store.version', { version }) : '', row.update && row.target ? t('android.store.updateAvailable', { name: row.target.versionName }) : ''].filter(Boolean).join(' · ');
  return h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: spacing.m, paddingVertical: spacing.s + 2 } },
    h(StoreIcon, { app: row.app, pkg: row.pkg, name: row.name, size }),
    h(View, { style: { flex: 1, minWidth: 0, gap: 2 } },
      h(Text, { onClick: onOpen ? () => onOpen(row.pkg) : undefined, style: { fontSize: typeScale.body, fontWeight: 600, color: th.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' } }, row.name),
      h(Text, { style: { fontSize: typeScale.caption, color: row.update ? th.accent : th.textDim, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' } }, detail)),
    busy ? h(JobBar, { job, compact: true }) : null,
    !busy && row.removable ? h(Button, { small: true, label: t('store.remove'), handsDeny: 'never', onClick: () => setAsking(true) }) : null,
    !busy && row.update && row.target ? h(Button, { small: true, label: t('android.action.update'), handsDeny: 'never',
      onClick: () => { if (M.needsConfirm(row.target)) { if (onOpen) onOpen(row.pkg); return; } A.install(row.target); } }) : null,
    // a Store install whose launcher entry isn't written yet opens too (androidstore.js open: Android starts, the entry comes)
    row.desktopId || row.pending ? h(Button, { small: true, disabled: opening, label: opening ? t('android.action.opening') : t('store.open'), onClick: () => A.open(row.pkg) }) : null);
}

// The rows of Store → Installed (every installed Android app) for a search
export function useAndroidRows() {
  const record = useStore(A.state, (s) => s.record);
  const launcher = useStore(A.state, (s) => s.launcher);
  const byId = useStore(A.state, (s) => s.byId);
  const labels = useStore(A.state, (s) => s.labels);
  const pending = useStore(A.state, (s) => s.pending);
  return useMemo(() => M.installedRows(record, launcher, byId, compareNames, labels).map((r) => (r.store && !r.desktopId && M.isPending(pending, r.pkg) ? { ...r, pending: true } : r)),
    [record, launcher, byId, labels, pending]);
}

// The section's Installed (its second column's first item)
export function AndroidInstalled({ query = '', onOpen }) {
  const th = useTheme();
  const rows = useAndroidRows();
  useEffect(() => { A.load(); }, []);
  const q = String(query || '').trim().toLowerCase();
  const shown = q ? rows.filter((r) => `${r.name} ${r.pkg}`.toLowerCase().includes(q)) : rows;
  return h(View, null,
    h(OffNotice),
    h(Outcome, { pkg: '' }),
    h(AndroidListOutcome, { shown: shown.map((r) => r.pkg) }),
    rows.length ? h(View, { style: { marginBottom: spacing.xl, marginTop: spacing.m } },
      h(Header, { th, count: rows.length }, t('android.store.installedTitle')),
      shown.length ? h(GroupBox, null, ...shown.map((r) => h(View, { key: r.pkg }, h(AndroidRow, { row: r, onOpen }), h(Outcome, { pkg: r.pkg, name: r.name }))))
        : h(Line, { th }, t('store.debian.none')))
      : h(Line, { th }, t('android.store.noneInstalled')),
    h(SourcesLine));
}

// Store → Updates: the Android apps with a newer version (each updated on its own: one install at a time, each the
// person's own click).
export function AndroidUpdates({ onOpen }) {
  const th = useTheme();
  const rows = useAndroidRows();
  const available = useStore(A.state, (s) => s.available);
  // opening Updates asks the commercial apps' vendors again (at most every few hours: androidstore.js checkUpdates)
  useEffect(() => { if (available) { A.load(); A.checkUpdates(); } }, [available]);
  const ups = rows.filter((r) => r.update);
  if (!ups.length) return null;
  return h(View, { style: { marginBottom: spacing.xl } },
    h(Header, { th, count: ups.length }, t('android.store.updatesTitle')),
    h(GroupBox, null, ...ups.map((r) => h(View, { key: r.pkg }, h(AndroidRow, { row: r, onOpen }), h(Outcome, { pkg: r.pkg, name: r.name })))));
}

// Android apps → Settings: what the two repositories are, each one's switch (person-only), checking them now.
export function AndroidSettings() {
  const th = useTheme();
  const repos = useStore(A.state, (s) => s.repos);
  const refreshing = useAndroidRefreshing();
  useEffect(() => { A.load(); }, []);
  const info = (r) => [
    r.updated > 0 ? t('android.store.repoUpdated', { date: formatDate(new Date(r.updated), 'short') }) : t('android.store.repoNever'),
    r.apps > 0 ? t('android.store.repoApps', { count: r.apps }) : '',
    r.expired ? t('android.store.repoExpired') : '',
    r.error ? t('android.store.repoError', { reason: t(M.errorKey(r.error), { code: r.error }) }) : '',
  ].filter(Boolean).join(' · ');
  return h(SettingsPage, null,
    h(AboutText, null, t('android.store.settingsAbout')),
    h(OffNotice),
    h(Outcome, { pkg: '' }),
    h(Group, { title: t('android.store.reposTitle') }, ...repos.map((r) => h(Row, {
      key: r.id, label: repoName(r.id), hint: `${t(`android.store.repoHint.${r.id}`)}\n${info(r)}`,
      // a plain (not pending) switch: the native call runs inside the person's click
      control: h(Toggle, { on: r.on, handsDeny: 'never', accessibilityLabel: repoName(r.id), onChange: (v) => A.setRepo(r.id, v) }),
    }))),
    h(Group, null,
      h(Row, { label: t('android.store.refreshLabel'), control: h(Button, { small: true, label: t('android.store.refreshNow'), busy: refreshing, onClick: () => A.refresh({ updates: true }) }) })),
    // microG (M4): its card, notice and switch live in Settings → Android (person-only); the Store names it and opens it
    microgAvailable() || androidSys.get().microg ? h(Group, { title: t('android.microg.title') },
      h(Row, { label: t('android.microg.storeRow'), hint: t('android.microg.what'),
        control: h(Button, { small: true, handsDeny: 'never', label: t('android.microg.storeOpen'),
          onClick: () => wm.open('settings', { args: { section: 'android', nonce: Date.now() } }) }) })) : null,
    h(Line, { th }, t('store.android.sources')));
}

// Store → Installed: an Android app's own buttons in the general list (Update and Remove for the apps the Store
// installed; its Open is the list's own). onRemove: the list's Remove asks first (ConfirmRemove under the row).
export function AndroidInstalledActions({ pkg, onRemove }) {
  const record = useStore(A.state, (s) => s.record[pkg] || null);
  const app = useStore(A.state, (s) => s.byId.get(pkg) || null);
  const job = useJob(pkg);
  if (job) return h(JobBar, { job, compact: true });
  const target = app && record ? M.updateTarget(app, record) : null;
  const update = !!(target && M.hasUpdate(app, record) && !M.needsConfirm(target));
  return h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: spacing.s } },
    M.removable(pkg, record ? { [pkg]: record } : null) ? h(Button, { small: true, label: t('store.remove'), handsDeny: 'never', onClick: onRemove }) : null,
    update ? h(Button, { small: true, label: t('android.action.update'), handsDeny: 'never', onClick: () => A.install(target) }) : null);
}
