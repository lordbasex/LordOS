// Store: LordOS apps (LordOS's own store: its installable apps and components, lordospages.js, and .lpk packages, no
// root) and Debian apps (our own package engine, server/src/pkg; install and remove go through the administration
// helper).
import {
  View, Text, Image, useTheme, useLocale, useAppWindow, useNavigateButtons, useStore, Button, ScrollView, SidebarItem, SectionTitle, SearchField, Hairline, EmptyState, GroupBox, Toolbar, ToolbarButton,
  packages, packageList, refreshPackages, useLauncherApps, launchApp, fs, formatBytes, wm, direction, typeScale, spacing, isSystemApp,
  admin, canDeactivate, deactivateApp, activateApp, webAppEntry, settings, addListener,
  useWebApps, suggestions, unseenSuggestions, refreshSuggestions, useSidebar, SidebarToggle, SidebarOverlay, SkinRegion, useSkinned, DenyView } from '@lordos/sdk';
import { storeViewModel } from './skinmodel.js';
import { memo, useEffect, useMemo, useRef, useState } from 'react';
import { AiDetail, AiDiscover, AiPage, CatalogCategory, CatalogResults, catalogApp, catalogApps, catalogCategoryCounts, searchCatalog } from './ai.js';
import { matches } from './search.js';
import { CATS, debian, useDebian } from './debian.js';
import { GLYPH } from './ui.js';
import { ConfirmRemove } from './confirmremove.js';
import { isMine, isSettings, installedFilters, filterInstalled, filterOk, systemOf } from './installedmodel.js';
import { DebianSettings, LordOSSettings, refreshLists } from './sectionsettings.js';
import { FilterChips, OriginChips, OriginColumn } from './origincol.js';
import { NATIVE, NativeDetail, NativeResults, NativeShop, nativeHits, nativeItem, nativeRows, openNative, useNative } from './lordospages.js';
import { nativeOfPackage } from './lordosmodel.js';   // a catalog package that is an Apps LordOS item opens as that item (QA RC2-02)
import { nameKey, nativeCats, installedSplit } from './lordosmodel.js';
import { EndsContext, MoreButton, makeEnds, usePaged, useSteps } from './endless.js';
import { WebAppsPage, WebCategory, WebDiscover, WebInstalled, WebResults, WebSettings, webCatalog, webHits, webCategoryCounts } from './webapps.js';
import { WebAppDetail } from './webdetail.js';
import { FlathubDetail, FlathubInstalled, FlathubPage, FlathubSettings, FlathubResults, FlathubUpdates, removeInstalled, useFlathub, useFlathubCounts, useFlathubTotal } from './flathubpages.js';
import { flathub } from '@lordos/sdk';
import { AndroidDetail, AndroidInstalled, AndroidInstalledActions, AndroidListOutcome, AndroidRowOutcome, RemoveAsk, AndroidPage, AndroidResults, AndroidSettings, AndroidUpdates, androidHits, loadAndroid, refreshAndroidCatalog,
  useAndroid, useAndroidData, useAndroidMine, useAndroidRefreshing, useAndroidUpdateCount } from './androidpages.js';
import { androidStore, androidModel } from '@lordos/sdk';

// The user's Downloads folder relative to home ("Downloads/"), from xdg-user-dirs; without it, the
// first of the usual names that exists, or the home folder itself.
function downloadsDir() {
  let conf = '';
  try { conf = fs.read('.config/user-dirs.dirs'); } catch (e) { /* no xdg-user-dirs */ }
  const m = /^XDG_DOWNLOAD_DIR="\$HOME\/([^"]+)"/m.exec(conf);
  if (m) return `${m[1]}/`;
  for (const d of ['Downloads', 'Descargas', 'Transferências']) {
    try { fs.list(d); return `${d}/`; } catch (e) { /* not there */ }
  }
  return '';
}

// Trust level of a package from its signature (see docs/SIGNING.md).
const TRUST = {
  lordos: { color: '#30d158', glyph: '◆' },
  verified: { color: '#0a84ff', glyph: '✓' },
  signed: { color: '#8e8e93', glyph: '✎' },
  unsigned: { color: '#ff9f0a', glyph: '⚠' },
};
function TrustBadge({ sig }) {
  const { t: tr } = useLocale();
  const level = sig?.trust || 'unsigned';
  const c = TRUST[level] || TRUST.unsigned;
  const label = level === 'lordos' ? tr('store.trust.lordos')
    : level === 'verified' ? tr('store.trust.verified', { name: sig.signer })
    : level === 'signed' ? tr('store.trust.signed', { name: sig.signer })
    : tr('store.trust.unsigned');
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
      <View style={{ width: 16, height: 16, borderRadius: 8, backgroundColor: c.color, alignItems: 'center', justifyContent: 'center' }}>
        <Text style={{ fontSize: 10, color: '#fff', lineHeight: 16 }}>{c.glyph}</Text>
      </View>
      <Text style={{ fontSize: 11, color: c.color }}>{label}</Text>
    </View>
  );
}

export function Icon({ size: s }) {
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, background: 'linear-gradient(180deg, #4fb4ff, #1463d6)',
      boxShadow: `0 ${s * 0.04}px ${s * 0.12}px rgba(0,0,0,0.35)`, alignItems: 'center', justifyContent: 'center' }}>
      <View style={{ width: s * 0.56, height: s * 0.46, marginTop: s * 0.1, borderRadius: s * 0.08, backgroundColor: '#fff' }} />
      <View style={{ position: 'absolute', top: s * 0.2, left: s * 0.34, width: s * 0.32, height: s * 0.26, borderRadius: s * 0.16,
        border: `${Math.max(2, s * 0.06)}px solid #fff` }} />
      <View style={{ position: 'absolute', top: s * 0.5, left: s * 0.36, width: s * 0.28, height: s * 0.07, borderRadius: s * 0.035, backgroundColor: '#1d72e0' }} />
    </View>
  );
}

// A section header (13/600, sentence case) above an inset list, with an optional count.
function ListHeader({ title, count }) {
  const t = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'baseline', gap: spacing.s, paddingHorizontal: spacing.xs, marginBottom: 6 }}>
      <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{title}</Text>
      {count != null ? <Text style={{ fontSize: typeScale.caption, color: t.textDim }}>{count}</Text> : null}
    </View>
  );
}

// An inset list (GroupBox) with a section header; rows are AppRow.
function List({ title, count, children, empty, style }) {
  const t = useTheme();
  const rows = (Array.isArray(children) ? children.flat() : [children]).filter(Boolean);
  return (
    <View style={[{ marginBottom: spacing.xl }, style]}>
      {title ? <ListHeader title={title} count={count} /> : null}
      <GroupBox>
        {rows.length ? rows : <Text style={{ fontSize: typeScale.body, color: t.textDim, paddingVertical: 10, lineHeight: 1.4, textAlign: 'start' }}>{empty}</Text>}
      </GroupBox>
    </View>
  );
}

// Page title (large title) with an optional subtitle.
export function PageTitle({ title, subtitle, children }) {
  const t = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s, marginBottom: spacing.xl }}>
      <View style={{ flex: 1, minWidth: 0, gap: spacing.xs }}>
        <Text style={{ fontSize: typeScale.largeTitle, fontWeight: 600, color: t.text, textAlign: 'start' }}>{title}</Text>
        {subtitle ? <Text style={{ fontSize: typeScale.callout, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{subtitle}</Text> : null}
      </View>
      {children}
    </View>
  );
}

// An app row: icon, name, detail and actions at the end.
export function AppRow({ icon, name, detail, extra, children, onClick, below }) {
  const t = useTheme();
  return (
    <View onClick={onClick} style={{ paddingVertical: spacing.s + 2, gap: spacing.s }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.m }}>
        {icon}
        <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{name}</Text>
          {detail ? <Text style={{ fontSize: typeScale.callout, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{detail}</Text> : null}
          {extra ? <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{extra}</Text> : null}
        </View>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: spacing.s }}>{children}</View>
      </View>
      {below || null}
    </View>
  );
}

export function Message({ msg }) {
  if (!msg) return null;
  return <Text style={{ fontSize: typeScale.callout, color: msg.ok ? '#30d158' : '#ff453a', marginBottom: spacing.m, lineHeight: 1.4, textAlign: 'start' }}>{msg.text}</Text>;
}

// ---- LordOS apps (.lpk) ----

// Confirmation before installing a file: what the package says and what it asks for. An .lpk that isn't LordOS's own
// (lpk_check's `installable`, decided in C) shows why and has no Install: apps from other authors are planned for 1.0.
function InstallFile({ path, onDone }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const isDeb = /\.deb$/i.test(path);
  const [info, setInfo] = useState(null);
  const [msg, setMsg] = useState(null);
  const [busy, setBusy] = useState(false);
  useEffect(() => {
    setMsg(null);
    if (isDeb) { setInfo(null); return; }
    try { setInfo(packages.inspect(path)); } catch (e) { setInfo(null); setMsg({ ok: false, text: tr('store.lordos.invalid', { error: e.message }) }); }
  }, [path]);
  const m = info?.manifest;
  const lang = useLocale().lang;
  const loc = (v) => (v && typeof v === 'object' ? v[lang] || v[lang.split('-')[0]] || v.en || Object.values(v)[0] : v) || '';
  const installed = m && packageList.get().find((p) => p.id === m.id);
  const refused = !isDeb && info && info.installable === false;
  const install = () => {
    if (isDeb) {
      setBusy(true);
      debian.installFile(path).then(() => { setMsg({ ok: true, text: tr('store.done.installed') }); onDone?.(); },
        (e) => setMsg({ ok: false, text: e.message })).finally(() => setBusy(false));
      return;
    }
    try {
      packages.install(path);
      setMsg({ ok: true, text: tr('store.lordos.installed', { name: loc(m.name) }) });
      onDone?.();
    } catch (e) { setMsg({ ok: false, text: e.message }); }
  };
  return (
    <View style={{ padding: spacing.xl, borderRadius: 12, backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.05)' : '#ffffff', border: `1px solid ${t.separator}`,
      boxShadow: '0 6px 20px rgba(0,0,0,0.18)', gap: spacing.m, marginBottom: spacing.xl }}>
      <View style={{ gap: 2 }}>
        <Text style={{ fontSize: typeScale.headline, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('store.file.title')}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', direction: 'ltr', textAlign: 'start' }}>{path.replace(fs.home(), '~')}</Text>
      </View>
      {m && (
        <View style={{ flexDirection: 'row', gap: spacing.m, alignItems: 'flex-start' }}>
          <Icon size={44} />
          <View style={{ flex: 1, minWidth: 0, gap: spacing.xs }}>
            <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{loc(m.name)} {m.version}</Text>
            {m.description ? <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.4, textAlign: 'start' }}>{loc(m.description)}</Text> : null}
            <Text style={{ fontSize: typeScale.callout, color: t.textDim, textAlign: 'start' }}>{tr('store.file.size', { size: formatBytes(info.size), files: info.files })}</Text>
            <Text style={{ fontSize: typeScale.callout, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>
              {tr('store.file.permissions', { list: (m.permissions || []).length ? m.permissions.join(', ') : tr('store.file.noPermissions') })}</Text>
            <TrustBadge sig={info.signature} />
            {installed && !msg?.ok && <Text style={{ fontSize: typeScale.callout, color: t.textDim, textAlign: 'start' }}>{tr('store.file.replaces', { version: installed.version })}</Text>}
          </View>
        </View>
      )}
      {isDeb && <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.4, textAlign: 'start' }}>{tr('store.file.deb')}</Text>}
      {refused && <Message msg={{ ok: false, text: tr('errors.lpk.notLordOS') }} />}
      <Message msg={msg} />
      {!msg?.ok && <debian.Refused />}
      <View style={{ flexDirection: 'row', gap: spacing.s, justifyContent: 'flex-end' }}>
        <Button label={tr('store.close')} onClick={() => onDone?.(true)} />
        {(m || isDeb) && !refused && !msg?.ok && <Button primary busy={busy} label={busy ? tr('store.working') : tr('store.install')} onClick={() => !busy && install()} />}
      </View>
    </View>
  );
}

// Apps LordOS → Installed (the top of its second column): LordOS's own items once installed (View opens their page,
// where Remove is; Open what they open) and the installed .lpk apps, with their trust, Remove and Open.
function LordOSInstalled({ query, onOpen, go }) {
  const { t: tr } = useLocale();
  const list = useStore(packageList);
  const { items, installed } = useNative();
  const [msg, setMsg] = useState(null);
  const [asking, setAsking] = useState(null);       // Remove asks first (ConfirmRemove)
  // one row per app: an optional LordOS app's packaged .lpk goes under its own entry's row (lordosmodel.js installedSplit)
  const split = installedSplit(items, (a) => installed.has(a.id), list);
  const pkgOf = new Map(split.owned.filter((x) => x.pkg).map((x) => [x.item.id, x.pkg]));
  const rows = nativeRows(items, installed).filter((a) => matches(query, [a.name, a.native.id, a.native.package], [a.comment]));
  const shown = split.rest.filter((p) => matches(query, [p.name, p.id], [p.description]));
  return (
    <View>
      <debian.Progress />
      <Message msg={msg} />
      <List title={tr('store.lordos.catalogTitle')} count={rows.length || null} empty={tr('store.lordos.noneNative')}>
        {rows.map((a) => (
          <AppRow key={a.id} icon={<a.Icon size={40} />} name={a.name} detail={a.comment} extra={tr('store.kind.native')}
            below={pkgOf.get(a.native.id) ? <PkgManage pkg={pkgOf.get(a.native.id)} onMsg={setMsg} /> : undefined}>
            <Button small label={tr('store.ai.view')} onClick={() => onOpen(a.native.id)} />
            {a.native.open ? <Button small label={tr('store.open')} onClick={() => openNative(a.native, go)} /> : null}
          </AppRow>
        ))}
      </List>
      {/* .lpk apps already installed still show here (to open or remove them); the list is hidden while there are none */}
      {shown.length ? <List title={tr('store.lordos.lpkTitle')} count={shown.length}>
        {shown.map((p) => (
          <AppRow key={p.id} icon={<p.Icon size={40} />} name={p.name} detail={p.description} extra={tr('store.version', { version: p.version })}
            below={asking === p.id
              ? <ConfirmRemove name={p.name} onNo={() => setAsking(null)} onYes={() => { setAsking(null); packages.remove(p.id); setMsg({ ok: true, text: tr('store.lordos.removed', { name: p.name }) }); }} />
              : <PkgManage pkg={p} onMsg={setMsg} />}>
            {!p.packaged && <Button small label={tr('store.remove')} onClick={() => setAsking(asking === p.id ? null : p.id)} />}
            <Button small label={tr('store.open')} onClick={() => launchApp(p.id)} />
          </AppRow>
        ))}
      </List> : null}
    </View>
  );
}

// Trust, "Modified by you", Restore original and Share my version (docs/SIGNING.md).
function PkgManage({ pkg, onMsg }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [st, setSt] = useState(null);
  const [rev, setRev] = useState(0);
  useEffect(() => { try { setSt(lord.sign.status(pkg.id)); } catch (e) { setSt(null); } }, [pkg.id, pkg.version, rev]);
  if (!st || !st.installed) return null;
  const restore = () => {
    try { lord.sign.restore(pkg.id); refreshPackages(); setRev((v) => v + 1); onMsg({ ok: true, text: tr('store.restore.done', { name: pkg.name }) }); }
    catch (e) { onMsg({ ok: false, text: e.message }); }
  };
  const share = () => {
    try {
      const key = lord.sign.userKey();
      const base = `${pkg.id}@${st.version} by ${st.signer || tr('store.trust.unknownAuthor')}`;
      const manifest = { ...pkgManifest(pkg), id: pkg.id, version: `${st.version}+mine`, basedOn: base };
      const out = lord.sign.share(pkg.id, JSON.stringify(manifest, null, 2), `${downloadsDir()}${pkg.id}-mine.lpk`);
      onMsg({ ok: true, text: tr('store.share.done', { path: out.replace(fs.home(), '~'), key: key.public.slice(0, 16) }) });
    } catch (e) { onMsg({ ok: false, text: e.message }); }
  };
  return (
    <View style={{ [direction() === 'rtl' ? 'marginRight' : 'marginLeft']: 52, gap: 6 }}>
      {st.hasOriginal ? <TrustBadge sig={st} /> : <Text style={{ fontSize: 11, color: t.textDim }}>{tr('store.manage.noOriginal')}</Text>}
      {st.modified && (
        <View style={{ gap: 4 }}>
          <Text style={{ fontSize: 12, color: '#ff9f0a', fontWeight: 600 }}>{tr('store.manage.modified', { count: st.changedCount })}</Text>
          {st.changed.slice(0, 6).map((c) => (
            <Text key={c.path} style={{ fontSize: 11, color: t.textDim }}>
              {tr(`store.manage.kind.${c.kind}`)} {c.path}
            </Text>
          ))}
          <View style={{ flexDirection: 'row', gap: spacing.s, marginTop: spacing.xs }}>
            {st.hasOriginal && <Button small label={tr('store.manage.restore')} onClick={restore} />}
            <Button small label={tr('store.manage.share')} onClick={share} />
          </View>
        </View>
      )}
    </View>
  );
}
const pkgManifest = (pkg) => ({ name: pkg.name, description: pkg.description, icon: 'icon.png', size: pkg.size, minSize: pkg.minSize, permissions: pkg.permissions });

// ---- installed apps (all of them: LordOS, packages, Linux, Flatpak and web apps) ----

// Every installed app, whatever its package system, each marked with it (its kind line), with a filter per system
// that has apps (installedmodel.js): All, LordOS apps, Linux apps (Debian), Flathub, Web apps, Deactivated. A LordOS
// app LordOS can do without is deactivated here, and activated again (sdk/appsoffactions.js; the core keeps "System
// app — part of LordOS"); a Linux app a Debian package brought is removed after its plan (debian.RemoveSheet).
// `only`: one system's apps and no filters (Linux apps (Debian) → Installed, in its second column).
// LordOS's own items once installed are rows too (kind "native", lordospages.js): View opens their page (onNative).
// A row, drawn again only when what it shows changes: `sig` is everything of the page's state its `render` reads, so a
// page that grows, a job's end or another row's question doesn't draw all of them (0.8.10.3).
const sameApp = (x, y) => x === y || (x.id === y.id && x.name === y.name && x.version === y.version && x.off === y.off && x.kind === y.kind && x.Icon === y.Icon && x.icon === y.icon);
const InstalledRow = memo(({ a, render }) => render(a), (p, n) => p.sig === n.sig && p.th === n.th && sameApp(p.a, n.a));

function InstalledPage({ query, filter: initial, only = null, empty = null, onNative = null, go = null }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const launcherAll = useLauncherApps({ all: true });
  const nat = useNative();
  const natKey = [...nat.installed].join();
  // an Android app the Store just removed is left out at once, while its launcher entry may still be listed (ws235)
  const adGone = useStore(androidStore.state, (st) => st.gone);
  const apps = useMemo(() => [...(adGone.length ? launcherAll.filter((a) => !(a.android && androidModel.isGone(adGone, a.android.pkg))) : launcherAll),
    ...nativeRows(nat.items, nat.installed)], [launcherAll, natKey, adGone]);
  const [filter, setFilter] = useState(() => filterOk(initial));
  const [removing, setRemoving] = useState(null);
  const [msg, setMsg] = useState(null);
  useEffect(() => { if (initial) setFilter(filterOk(initial)); }, [initial]);
  debian.useGen(); debian.useOwners();   // which package brought an app (canRemove); never a job's progress lines (0.8.10.3)
  const fhJob = useStore(flathub.state, (st) => st.job);
  const mine = only ? apps.filter((a) => systemOf(a) === only) : apps;
  const shown = filterInstalled(mine, only ? 'all' : filter).filter((a) => matches(query, [a.name, a.id, a.genericName], [a.comment]));
  // hundreds of apps with Debian's and Flathub's: a page of rows at a time as the list is scrolled (endless.js)
  const { limit, more } = usePaged(shown.length, `${only}|${filter}|${query}`);
  // the kind, and a LordOS app's or package's own version (manifest "version")
  // an Android app the Store installed: its version too (the catalog's name for it)
  const adRecord = useStore(androidStore.state, (st) => st.record);
  // an Android app the catalog knows: its summary (in the person's language when the repository has it), else the
  // entry's line (said by LordOS, sdk/apps.js)
  const adById = useStore(androidStore.state, (st) => st.byId);
  const adSummary = (a) => (a.android && a.android.pkg && adById.get(a.android.pkg)?.summary) || '';
  const adVersion = (a) => { const r = a.android && adRecord[a.android.pkg]; return r ? androidStore.versionLabel(a.android.pkg, r.versionCode) : ''; };
  const kind = (a) => (a.android ? (adVersion(a) ? tr('store.kindVersion', { kind: tr('store.kind.android'), v: adVersion(a) }) : tr('store.kind.android')) : a.version && a.kind !== 'linux' ? tr('store.kindVersion', { kind: tr(`store.kind.${a.kind}`), v: a.version }) : tr(`store.kind.${a.kind}`));
  const builtin = (a) => a.kind === 'lordos' && isSystemApp(a.id);
  const deactivate = (a) => {
    const r = deactivateApp(a.id);
    setMsg(r.ok ? { ok: true, text: tr('store.off.done', { name: a.name }) } : { ok: false, text: tr(`store.off.refused.${r.reason}`, { name: a.name }) });
  };
  const activate = (a) => { activateApp(a.id); setMsg({ ok: true, text: tr('store.off.activated', { name: a.name }) }); };
  const detailOf = (a) => adSummary(a) || a.comment || a.genericName || '';
  const extraOf = (a) => (a.off ? `${kind(a)} · ${tr('store.off.badge')}` : kind(a));
  const steps = useSteps(Math.min(shown.length, limit), `${only}|${filter}|${query}`, 5, 4);   // the rows after the first ones come a few at a time
  const nav = useRef(null);
  nav.current = { go, onNative };
  const row = (a) => (
    <AppRow icon={<View style={{ opacity: a.off ? 0.45 : 1 }}><a.Icon size={32} /></View>} name={a.name} detail={detailOf(a)}
      extra={extraOf(a)}
      below={removing === a.id ? (a.android ? <RemoveAsk name={a.name} onNo={() => setRemoving(null)} onYes={() => { setRemoving(null); androidStore.remove(a.android.pkg); }} />
        : a.kind === 'flatpak'
        ? <ConfirmRemove name={a.name} onNo={() => setRemoving(null)} onYes={() => { setRemoving(null); if (!fhJob) removeInstalled(a).then((ok) => setMsg(ok ? { ok: true, text: tr('flathub.msg.uninstallDone', { name: a.name }) } : flathub.state.get().msg)); }} />
        : <debian.RemoveSheet app={a} onClose={() => setRemoving(null)} />)
        // an Android app's last outcome under its row: a failed Remove or Update says why (android.err.*)
        : a.android && a.android.pkg ? <AndroidRowOutcome pkg={a.android.pkg} name={a.name} /> : null}>
      {/* a system app is part of LordOS: never removable here (docs/SIGNING.md, "Verified system code"); the ones
          LordOS can do without are deactivated instead (sdk/appsoffmodel.js) */}
      {builtin(a) && !canDeactivate(a.id) && <Text style={{ fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap' }}>{tr('store.systemApp')}</Text>}
      {builtin(a) && canDeactivate(a.id) && (a.off
        ? <Button small primary label={tr('store.off.activate')} onClick={() => activate(a)} />
        : <Button small label={tr('store.off.deactivate')} onClick={() => deactivate(a)} />)}
      {/* an Android app: Update and Remove (the Store's own ones) inside the person's click (androidpages.js) */}
      {a.android && a.android.pkg ? <AndroidInstalledActions pkg={a.android.pkg} onRemove={() => setRemoving(removing === a.id ? null : a.id)} /> : null}
      {a.kind === 'linux' && !a.android && debian.canRemove(a) && <Button small label={tr('store.remove')} disabled={!admin.available()}
        onClick={() => setRemoving(removing === a.id ? null : a.id)} />}
      {a.kind === 'flatpak' && flathub.available() && <Button small label={tr('store.remove')} disabled={!!fhJob}
        onClick={() => !fhJob && setRemoving(removing === a.id ? null : a.id)} />}
      {a.native && onNative && <Button small label={tr('store.ai.view')} onClick={() => nav.current.onNative(a.native.id)} />}
      {a.native ? (a.native.open && <Button small label={tr('store.open')} onClick={() => openNative(a.native, nav.current.go)} />)
        : !a.off && <Button small label={tr('store.open')} onClick={() => launchApp(a.id)} />}
    </AppRow>
  );
  return (
    <View>
      {only ? null : <FilterChips value={filter} filters={installedFilters(apps, filter)} onChange={setFilter} />}
      <debian.Progress />
      <Message msg={msg} />
      {/* an Android app's outcome whose row isn't listed (any more, or under this filter) */}
      <AndroidListOutcome shown={shown.slice(0, limit).filter((a) => a.android && a.android.pkg).map((a) => a.android.pkg)} />
      <List count={null} empty={!only && filter === 'off' ? tr('store.off.none') : query.trim() || !empty ? tr('store.debian.none') : empty}>
        {shown.slice(0, Math.min(limit, steps)).map((a) => (
          <InstalledRow key={a.id} a={a} render={row} th={t} sig={`${detailOf(a)}|${extraOf(a)}|${removing === a.id}|${!!fhJob}|${a.kind === 'linux' && !a.android && debian.canRemove(a)}|${admin.available()}|${flathub.available()}|${!!(a.native && a.native.open)}`} />
        ))}
      </List>
      <MoreButton left={shown.length - limit} onMore={more} />
    </View>
  );
}

// ---- window ----

// Where the window is: a page ('discover', 'installed', 'updates', 'ai', …) or an origin ('src:lordos', 'src:debian',
// 'src:flathub', 'src:web') with `sub`, its category in the second column (null: all of it; MINE: its Installed)
// and, over it, an app page (`app`: a Debian package; `ai`: true for a catalog app; `web`: true for a web app, its id;
// `native`: true for one of Apps LordOS's own items, its id).
// Back returns to the page.
// a small window (a Workspaces tile): below SIDE_AT the pages and categories hide behind a toolbar button
const SIDE_AT = 720;
const SIDE_W = 250, SIDE_MIN = 190, SIDE_MAX = 380;      // 250 (2026-11-23): "Apps de GNU/Linux (Debian)" whole at the default width
const PAGE_GLYPH = { flathub: GLYPH.flathub, suites: GLYPH.suites, remote: GLYPH.remote, commercial: GLYPH.commercial, suggested: GLYPH.suggested, discover: GLYPH.discover, installed: GLYPH.installed, updates: GLYPH.updates, ai: GLYPH.ai, webapps: GLYPH.webapps, lordos: GLYPH.lordos };

export default function Store() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { args } = useAppWindow();
  const [page, setPage] = useState('discover');
  const [sub, setSub] = useState(null);         // an origin page's category (its second column), or null for all
  // Flathub's page: a subcategory of its category (fhSub) or one of its home's collections opened by "See all" (fhColl)
  const [fhSub, setFhSub] = useState(null);
  const [fhColl, setFhColl] = useState(null);
  const [app, setApp] = useState(null);
  // the mouse's back and forward buttons (GitHub #234): back leaves an app's page, forward opens the one just left
  const leftApp = useRef(null);
  useNavigateButtons((d) => {
    if (d === 'back' && app) { leftApp.current = app; setApp(null); }
    else if (d === 'forward' && !app && leftApp.current) { setApp(leftApp.current); leftApp.current = null; }
  });
  const [query, setQuery] = useState('');
  const [file, setFile] = useState(null);
  const deb = useDebian();
  const fh = useFlathub();
  // Android apps (androidpages.js): listed only when the bridge's source is there, else "Soon" as before
  const droid = useAndroid();
  // its catalog, installed apps and updates are read once the Store opens (lord-server's own cache; fetched again when
  // a day old): the sidebar's counts and the Updates badge
  useEffect(() => { if (droid.available) loadAndroid(); }, [droid.available]);
  const ad = useAndroidData();
  const adUpdates = useAndroidUpdateCount();
  const adMine = useAndroidMine();
  const adRefreshing = useAndroidRefreshing();
  const adLabel = (c) => ad.names[c] || c;
  const launcher = useLauncherApps();
  // the pages of before (Settings, Search and links open them by name) are now an origin's pages; a category of
  // Discover's shelves is the Linux apps' one
  const go = (p, c = null) => {
    setApp(null);
    if (p === 'flathub') p = 'src:flathub';
    else if (p === 'webapps') p = 'src:web';
    else if (p === 'lordos') p = 'src:lordos';
    else if (p === 'android') p = 'src:android';
    else if (p.startsWith('cat:')) { c = p.slice(4); p = 'src:debian'; }
    setPage(p); setSub(c); setFhSub(null); setFhColl(null);
  };
  const pickSub = (c) => { setSub(c); setFhSub(null); setFhColl(null); };
  const side = useSidebar(SIDE_AT);
  // the sidebar's width: dragged at its edge between SIDE_MIN and SIDE_MAX, kept in settings (2026-11-20: long names
  // such as "Linux apps (Debian)" were cut)
  const savedW = useStore(settings, (st) => st.storeSideWidth);
  const [dragW, setDragW] = useState(null);
  const clampSide = (w) => Math.round(Math.max(SIDE_MIN, Math.min(SIDE_MAX, Number(w) || SIDE_W)));
  const sideW = clampSide(dragW ?? savedW ?? SIDE_W);
  const startSide = (e) => {
    const x0 = e.x, w0 = sideW, rtl = direction() === 'rtl';
    const at = (m) => clampSide(w0 + (rtl ? x0 - m.x : m.x - x0));
    const off = [addListener('pointermove', (m) => setDragW(at(m))),
      addListener('pointerup', (m) => { off.forEach((f) => f()); setDragW(null); settings.set((st) => ({ ...st, storeSideWidth: at(m) })); })];
  };
  // Each page, search and app opens at the top (#20); back from an app returns to where the list was.
  const scroll = useRef(null);
  // the long lists load their next page near the end of the scroll (endless.js)
  const ends = useMemo(() => makeEnds(scroll), []);
  const listAt = useRef(null);
  const listKey = `${page}|${sub}|${fhSub}|${fhColl}|${query}`;
  useEffect(() => { ends.reset(); }, [listKey, app]);
  useEffect(() => { ends.limits.clear(); ends.steps.clear(); }, [listKey]);      // a list is as long as it was only back from an app's page
  useEffect(() => {
    const at = listAt.current;
    if (app || !at) return;
    listAt.current = null;
    if (at.key === listKey) scroll.current?.scrollTo(at.y);
  }, [app]);
  useEffect(() => {
    if (args?.install) setFile(args.install);
    if (args?.page) go(args.page, args.sub || null);
    if (args?.app) openAi(args.app);
    if (args?.native) openNativeItem(args.native);
    if (args?.webapp) openWeb(args.webapp);
    // from Search (Discover, every system); with a page, that section's own search
    if (args?.search) { setQuery(args.search); if (!args.page) go('discover'); }
  }, [args?.nonce]);
  const sug = useStore(suggestions);
  useEffect(() => { refreshSuggestions(); }, []);                  // the hardware may have changed since the last look
  const unseen = page === 'suggested' ? 0 : unseenSuggestions(sug.list).length;    // new suggestions (the page's badge)
  // the Debian apps of each category, plus the catalog apps that declare it (Steam in Games)
  const counts = (() => {
    const c = { ...debian.categoryCounts() };
    for (const [k, n] of Object.entries(catalogCategoryCounts())) c[k] = (c[k] || 0) + n;
    return c;
  })();
  const src = page.startsWith('src:') ? page.slice(4) : null;
  const fhCounts = useFlathubCounts();
  const webCounts = useMemo(() => webCategoryCounts(), []);
  // an origin's second column: All, then its categories with how many apps each has
  const nat = useNative();
  const natCats = useMemo(() => nativeCats(nat.items), [nat.items]);
  const subCounts = src === 'debian' ? counts : src === 'flathub' ? fhCounts : src === 'web' ? webCounts : src === 'lordos' ? natCats.counts
    : src === 'android' && droid.available ? ad.counts : null;
  const subCats = src === 'lordos' ? natCats.cats : src === 'android' ? ad.cats : CATS;
  // Android's categories come named with the catalog, in the session's language (lord.android.store.categories())
  const subLabel = src === 'android' ? adLabel : null;
  const subCatKey = src === 'lordos' ? 'store.native.cat.' : 'store.cat.';   // Apps LordOS's own categories (lordosmodel.js)
  // All: how many apps the origin shows (a Flathub app may be in several categories, so not the categories' sum)
  const fhTotal = useFlathubTotal();
  const subTotal = src === 'flathub' ? fhTotal : src === 'lordos' ? nat.items.length : src === 'android' ? ad.list.length : subCounts ? CATS.reduce((a, c) => a + (subCounts[c] || 0), 0) : 0;
  // how many of the origin's apps are installed (its second column's Installed)
  const fhInstalled = useStore(flathub.state, (st) => st.installed.length);
  const webInstalled = useWebApps().length;
  const allApps = useLauncherApps({ all: true });
  const debInstalled = useMemo(() => allApps.filter((a) => systemOf(a) === 'debian').length, [allApps]);
  // LordOS's: the rows its Installed page lists (an optional app and its packaged .lpk are one: lordosmodel.js installedSplit)
  const lpkList = useStore(packageList);
  const lordosInstalled = useMemo(() => installedSplit(nat.items, (a) => nat.installed.has(a.id), lpkList).count, [nat.items, nat.installed, lpkList]);
  const mineCount = src === 'flathub' ? fhInstalled : src === 'web' ? webInstalled : src === 'debian' ? debInstalled : src === 'lordos' ? lordosInstalled : src === 'android' ? adMine : 0;
  const remember = () => { if (!app) listAt.current = { key: listKey, y: scroll.current?.offset() || 0 }; };
  const openDeb = (name) => { remember(); setApp({ name, ai: false }); };
  const openAi = (name) => { remember(); setApp({ name, ai: true }); };
  const openWeb = (id) => { remember(); setApp({ name: id, web: true }); };
  const openFlathub = (id) => { remember(); setApp({ name: id, flathub: true }); };
  const openAndroid = (pkg) => { remember(); setApp({ name: pkg, android: true }); };
  function openNativeItem(id) { if (!nativeItem(id)) return; remember(); setApp({ name: id, native: true }); }
  const srcTitle = { lordos: tr('store.page.lordos'), debian: tr('store.src.debian'), flathub: tr('store.page.flathub'), web: tr('store.page.webapps'), android: tr('store.src.android') };
  const pageTitle = src ? [srcTitle[src], isMine(sub) ? tr('store.page.installed') : isSettings(sub) ? tr('store.sub.settings') : sub ? (src === 'android' ? adLabel(sub) : tr(src === 'lordos' ? `store.native.cat.${sub}` : `store.cat.${sub}`)) : null, src === 'flathub' && sub && fhSub ? tr(`flathub.sub.${fhSub}`) : null,
    src === 'flathub' && !sub && fhColl ? tr(`flathub.coll.${fhColl}`) : null].filter(Boolean).join(' · ') : tr(`store.page.${page}`);
  const appTitle = app && (app.native ? tr(nameKey(nativeItem(app.name))) : app.android ? androidStore.nameOf(app.name) : app.flathub ? flathub.catalogApp(app.name)?.name : app.web ? webCatalog().find((a) => a.id === app.name)?.name || webAppEntry(app.name)?.name
    : app.ai ? catalogApp(app.name)?.name : (lord.pkg?.info?.(app.name, {})?.app?.name)) || app?.name;
  // (2026-11-23) inside a package system's section the search is that system's (its shop: typed in its Installed it
  // narrows that list, in its Settings it goes to the shop); on the Store's own pages it searches every system, and the
  // pages that don't list apps by a search (Updates, For this computer, the picks) send it to Discover
  const searchable = !app && (src ? !isSettings(sub) : ['discover', 'installed'].includes(page));
  const onSearch = (v) => {
    setQuery(v);
    if (!v) return;
    if (src && isSettings(sub)) pickSub(null);
    else if (!src && !searchable) go('discover');
  };
  const fhWorking = useStore(flathub.state, (x) => !!x.busy || !!x.job);
  const debJob = useStore(debian.state, (x) => !!x.job);
  // the section's update icon, next to its search: Flathub's catalog; the package lists (Debian's and LordOS's own items
  // come from them); web apps have nothing to fetch
  const refresh = !src || app ? null
    : src === 'flathub' ? (fh.on ? { title: tr('store.refresh.flathub'), busy: fhWorking, run: () => flathub.loadCatalog({ fetch: true }) } : null)
    : src === 'debian' || src === 'lordos' ? (debian.available() ? { title: tr('store.refresh.lists'), busy: debJob || !admin.available(), run: refreshLists } : null)
    : src === 'android' && droid.available ? { title: tr('store.refresh.android'), busy: adRefreshing, run: refreshAndroidCatalog }
    : null;
  let body;
  if (app) body = app.native ? <NativeDetail id={app.name} go={go} /> : app.android ? <AndroidDetail id={app.name} /> : app.flathub ? <FlathubDetail id={app.name} /> : app.web ? <WebAppDetail id={app.name} /> : app.ai ? (nativeOfPackage(NATIVE, app.name) ? <NativeDetail id={nativeOfPackage(NATIVE, app.name).id} go={go} /> : <AiDetail pkg={app.name} />) : <debian.Details name={app.name} />;
  else if (src && isSettings(sub)) {
    // the section's Settings (under Installed in its second column): what sat above its shop until 2026-11-23
    body = src === 'flathub' ? <FlathubSettings /> : src === 'web' ? <WebSettings /> : src === 'lordos' ? <LordOSSettings /> : src === 'android' ? <AndroidSettings /> : <DebianSettings />;
  }
  else if (src && isMine(sub)) {
    // the origin's own installed apps, with their usual actions (Installed, at the top of its second column)
    body = src === 'lordos' ? <LordOSInstalled query={query} onOpen={openNativeItem} go={go} />
      : src === 'flathub' ? <FlathubInstalled query={query} onOpen={openFlathub} />
      : src === 'web' ? <WebInstalled query={query} onOpen={openWeb} />
      : src === 'android' ? <AndroidInstalled query={query} onOpen={openAndroid} />
      : <InstalledPage query={query} only="debian" empty={tr('store.installed.noneDebian')} />;
  }
  else if (src === 'lordos') {
    // LordOS's own store: its items' cards. Third-party .lpk apps aren't offered for now (maintainer, 2026-11-30), so
    // the page no longer lists .lpk files found in the home folder
    body = <NativeShop query={query} cat={sub} onOpen={openNativeItem} go={go} />;
  }
  else if (src === 'debian') {
    body = sub ? (
      <View style={{ gap: 26 }}>
        <CatalogCategory cat={sub} query={query} onOpen={openAi} />
        <debian.Category cat={sub} query={query} onOpen={openDeb} />
      </View>
    ) : <debian.Discover query={query} onOpen={openDeb} onCategory={(c) => go('src:debian', c)} top={null} hide={[]} />;
  }
  else if (src === 'flathub') {
    body = <FlathubPage query={query} onOpen={openFlathub} category={sub} sub={fhSub} coll={sub ? null : fhColl}
      onCategory={pickSub} onSub={setFhSub} onCollection={setFhColl} />;
  }
  else if (src === 'android') body = <AndroidPage query={query} cat={sub} onOpen={openAndroid} onCategory={pickSub} />;
  else if (src === 'web') body = sub ? <WebCategory cat={sub} query={query} onOpen={openWeb} /> : <WebAppsPage query={query} onOpen={openWeb} />;
  else if (page === 'discover') {
    // while searching, the catalog apps that match come first (#37), then the web apps that match
    // (and the package results leave them out)
    const hits = query.trim() ? searchCatalog(catalogApps(), query) : [];
    const web = query.trim() ? webHits(query) : 0;
    const fhHits = query.trim() && fh.on ? flathub.state.get().catalog.length : 0;
    const natHits = nativeHits(query);
    const adHits = droid.available ? androidHits(query) : 0;
    const top = !query.trim() ? (
      <View style={{ gap: 26 }}>
        <AiDiscover onOpen={openAi} onOpenDeb={openDeb} onMore={() => go('ai')} />
        <WebDiscover onOpen={openWeb} onMore={() => go('webapps')} />
      </View>
    ) : hits.length || web || fhHits || natHits || adHits ? (
      <View style={{ gap: 26 }}>
        {natHits ? <NativeResults query={query} onOpen={openNativeItem} go={go} /> : null}
        {hits.length ? <CatalogResults query={query} onOpen={openAi} /> : null}
        {web ? <WebResults query={query} onOpen={openWeb} /> : null}
        {fhHits ? <FlathubResults query={query} onOpen={openFlathub} onMore={() => go('flathub')} /> : null}
        {adHits ? <AndroidResults query={query} onOpen={openAndroid} onMore={() => go('android')} /> : null}
      </View>
    ) : null;
    body = <debian.Discover query={query} onOpen={openDeb} onCategory={(c) => go('src:debian', c)} top={top} hide={hits.map((a) => a.package)} />;
  }
  else if (page === 'suggested') body = <debian.SuggestedPage />;
  else if (page === 'ai') body = <AiPage query={query} onOpen={openAi} />;
  else if (page === 'commercial') body = <AiPage section="commercial" query={query} onOpen={openAi} onPage={go} />;
  else if (page === 'remote') body = <AiPage section="remote" query={query} onOpen={openAi} />;
  else if (page === 'suites') body = <AiPage section="suites" query={query} onOpen={openAi} />;
  else if (page === 'installed') body = <InstalledPage query={query} filter={args?.filter} onNative={openNativeItem} go={go} />;
  else body = <View><AndroidUpdates onOpen={openAndroid} /><FlathubUpdates /><debian.Updates /></View>;
  const item = (id, label, detail, glyph) => (
    <SidebarItem key={id} icon={glyph} label={label} detail={detail || null} selected={!app && page === id}
      onClick={() => { if (id !== page) setQuery(''); go(id); if (side.narrow) side.close(); }} />
  );
  const sidebar = (
      // above the column after it: its edge handle reaches 3 px over that column, which would otherwise take the press
      <View style={{ width: side.narrow ? undefined : sideW, flex: side.narrow ? 1 : undefined, backgroundColor: t.sidebarBg, zIndex: side.narrow ? 0 : 1 }}>
        <Hairline edge="end" />
        {side.narrow ? null : <View onMouseDown={startSide} style={{ position: 'absolute', top: 0, bottom: 0, zIndex: 2, ...(direction() === 'rtl' ? { left: -3 } : { right: -3 }), width: 7, cursor: 'ew-resize' }} />}
        <ScrollView style={{ flex: 1, paddingHorizontal: 10, paddingTop: 4 }}>
          <SectionTitle>{tr('store.section.store')}</SectionTitle>
          {item('discover', tr('store.page.discover'), null, PAGE_GLYPH.discover)}
          {item('suggested', tr('store.page.suggested'), unseen, PAGE_GLYPH.suggested)}
          {item('installed', tr('store.page.installed'), launcher.length + nat.installed.size, PAGE_GLYPH.installed)}
          {item('updates', tr('store.page.updates'), (deb.upgrades?.length || 0) + adUpdates, PAGE_GLYPH.updates)}
          <SectionTitle>{tr('store.section.origin')}</SectionTitle>
          {item('src:debian', tr('store.src.debian'), null, GLYPH.debian)}
          {fh.supported ? item('src:flathub', tr('store.page.flathub'), null, PAGE_GLYPH.flathub) : null}
          {item('src:web', tr('store.page.webapps'), webCatalog().length, PAGE_GLYPH.webapps)}
          {item('src:lordos', tr('store.page.lordos'), null, PAGE_GLYPH.lordos)}
          {/* what comes later, said as such and not clickable */}
          <View style={{ opacity: 0.45 }}><SidebarItem icon={GLYPH.wine} label={tr('store.src.wine')} detail={tr('store.soon')} /></View>
          {droid.available ? item('src:android', tr('store.src.android'), ad.list.length || null, GLYPH.android)
            : <View style={{ opacity: 0.45 }}><SidebarItem icon={GLYPH.android} label={tr('store.src.android')} detail={tr('store.soon')} /></View>}
          <SectionTitle>{tr('store.section.picks')}</SectionTitle>
          {item('ai', tr('store.page.ai'), catalogApps('ai').length, PAGE_GLYPH.ai)}
          {catalogApps('commercial').length ? item('commercial', tr('store.page.commercial'), catalogApps('commercial').length, PAGE_GLYPH.commercial) : null}
          {catalogApps('remote').length ? item('remote', tr('store.page.remote'), catalogApps('remote').length, PAGE_GLYPH.remote) : null}
          {catalogApps('suites').length ? item('suites', tr('store.page.suites'), catalogApps('suites').length, PAGE_GLYPH.suites) : null}
          <View style={{ height: 12 }} />
        </ScrollView>
        <View style={{ paddingHorizontal: 20, paddingBottom: 12, paddingTop: 6 }}><debian.Status /></View>
      </View>
  );
  // (0.8.9.6.2) app skins (docs/THEMES-GUIDE.md, "App skins → Store"): the pages' list and the toolbar may be a theme's;
  // the pages, the cards and every install stay the Store's
  const skinned = useSkinned('store');
  const vm = skinned ? (() => {
    const pages = [
      { id: 'discover', label: tr('store.page.discover'), group: 'store' },
      { id: 'suggested', label: tr('store.page.suggested'), count: unseen, group: 'store' },
      { id: 'installed', label: tr('store.page.installed'), count: launcher.length + nat.installed.size, group: 'store' },
      { id: 'updates', label: tr('store.page.updates'), count: (deb.upgrades?.length || 0) + adUpdates, group: 'store' },
      { id: 'src:debian', label: tr('store.src.debian'), group: 'origin' },
      ...(fh.supported ? [{ id: 'src:flathub', label: tr('store.page.flathub'), group: 'origin' }] : []),
      { id: 'src:web', label: tr('store.page.webapps'), count: webCatalog().length, group: 'origin' },
      { id: 'src:lordos', label: tr('store.page.lordos'), group: 'origin' },
      { id: 'wine', label: tr('store.src.wine'), group: 'origin', soon: true },
      droid.available ? { id: 'src:android', label: tr('store.src.android'), count: ad.list.length || undefined, group: 'origin' } : { id: 'android', label: tr('store.src.android'), group: 'origin', soon: true },
      { id: 'ai', label: tr('store.page.ai'), count: catalogApps('ai').length, group: 'picks' },
      ...['commercial', 'remote', 'suites'].filter((x) => catalogApps(x).length).map((x) => ({ id: x, label: tr(`store.page.${x}`), count: catalogApps(x).length, group: 'picks' })),
    ];
    return storeViewModel({ pages, page, title: app ? appTitle : pageTitle, inApp: !!app, query, searchHint: src ? tr(`store.search.in.${src}`) : tr('store.search'), refresh }, {
      go: (id) => { const p = pages.find((x) => x.id === id && !x.soon); if (p) { if (id !== page) setQuery(''); go(id); } },
      back: () => { if (app) setApp(null); },
      search: (q) => { if (!app) onSearch(String(q || '')); },
      refresh: () => { if (refresh && !refresh.busy) refresh.run(); },
    });
  })() : null;
  return (
    // handsDeny: installing and removing software is the person's own; an AI agent never uses the Store (docs/HANDS.md)
    <DenyView handsDeny style={{ flex: 1, flexDirection: 'row' }}>
      {side.narrow ? null : <SkinRegion app="store" region="sidebar" model={vm}>{sidebar}</SkinRegion>}
      {subCounts && !app && !side.narrow ? <OriginColumn sub={sub} cats={subCats} counts={subCounts} total={subTotal} mine={mineCount} onPick={pickSub} catKey={subCatKey} labelOf={subLabel} /> : null}
      <View style={{ flex: 1, minWidth: 0 }}>
        <SkinRegion app="store" region="toolbar" model={vm}>
        <Toolbar>
          {side.narrow ? <SidebarToggle small shown={side.shown} onClick={side.toggle} /> : null}
          {app ? <ToolbarButton icon={direction() === 'rtl' ? '›' : '‹'} iconSize={20} small title={tr('store.back')} onClick={() => setApp(null)} /> : null}
          <View style={{ flex: 1, minWidth: 0 }}>
            <Text style={{ fontSize: typeScale.headline, fontWeight: 600, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{app ? appTitle : pageTitle}</Text>
          </View>
          {refresh ? <ToolbarButton icon={GLYPH.updates} small title={refresh.title} accessibilityLabel={refresh.title} disabled={refresh.busy} onClick={refresh.run} /> : null}
          {!app ? <SearchField defer resetKey={`${page}|${sub || ''}`} value={query} onChange={onSearch} placeholder={src ? tr(`store.search.in.${src}`) : tr('store.search')} width={side.narrow ? 150 : 200} /> : null}
        </Toolbar>
        </SkinRegion>
        <EndsContext.Provider value={ends}>
        <ScrollView scrollRef={scroll} onScroll={ends.check} resetKey={app ? `app:${app.native ? 'native' : app.android ? 'android' : app.flathub ? 'flathub' : app.web ? 'web' : app.ai ? 'ai' : 'deb'}:${app.name}` : listKey} style={{ flex: 1, paddingHorizontal: side.narrow ? 16 : 24, paddingTop: side.narrow ? 14 : 20 }}>
          {subCounts && !app && side.narrow ? <OriginChips sub={sub} cats={subCats} counts={subCounts} onPick={pickSub} catKey={subCatKey} labelOf={subLabel} /> : null}
          {file && <InstallFile path={file} onDone={(cancel) => cancel && setFile(null)} />}
          {body}
          <View style={{ height: 24 }} />
        </ScrollView>
        </EndsContext.Provider>
      </View>
      {side.narrow && side.shown ? <SidebarOverlay width={sideW} onClose={side.close}>{sidebar}</SidebarOverlay> : null}
    </DenyView>
  );
}
