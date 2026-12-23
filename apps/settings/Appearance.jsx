// Settings → Appearance (0.8.9.6.3; the mockup approved by the maintainer on 2026-11-28, docs/design/THEMES-CATALOG.md):
// a gallery of desktop styles, official and community, installed or listed in LordOS's verified styles catalog.
//   - the hero: the style in use, whatever is picked below, until another is applied (GitHub #587): its large picture
//     (its real screenshots when the catalog has them, else drawn from its wallpaper and chrome), its name, ★ Official
//     or Community, In use, author, categories, version, description, the Preview control (Dark / Light: only the
//     pictures of the hero and the cards, never the system's mode; it opens on the mode in use), its own wallpaper and
//     Style Settings;
//   - search, the filters with their counts and Install from a File… (a panel: drop the .zip or choose it, and what is
//     checked before it runs);
//   - the categories as stacked cards that fan out under the pointer (a style can be in several), and a category's
//     grid of style cards (lift and "See How It Looks" under the pointer; a click picks it into the bar under the page);
//   - each style's page ("ficha") with tabs: General (Mode, accent, transparency, scroll bars, its wallpaper: they apply
//     to all of LordOS), Windows (the window options), "<Style> Options" (its theme.json options and parts) and About.
//     General and Windows show only what the style follows (theme.json "supports", sdk/thememeta.js themeSupports) and
//     say so when they leave something out.
//   - the bar under the page (AppearanceBar, drawn by index.jsx after its scroll view): the picked style's picture, name,
//     badges and buttons (Apply, Install, Remove, Style Settings: its page), in view wherever the gallery is scrolled;
//     a double click on a card applies it (a click only picks; an agent's double click only picks);
// Install, Update, Remove and Apply are final buttons for Hands (an agent never presses them); installing from a file
// stays the person's own (the file dialog), as before. The catalog is fetched only when this page opens (at most every
// 6 hours) or on Refresh, by lord-server, which verifies it in C; this page gets only the clean copy. The pure parts are
// sdk/themecatalog.js (server/tests/theme_catalog_model_test.mjs).
import {
  View, Text, Image, useTheme, useLocale, useSettings, themes, wm, spacing, typeScale, SearchField, Segmented, Button, Toggle,
  direction, openUrl, lordosVersion, useKeyboard, FilePicker, WindowSheet, ConfirmDialog, createStore, useStore, tOptional,
  lordosWallpapers, wallpaperThumb, themeWallpaperRef, stillItems, stillThumb, useFilesDrop, FilesDropHint, sunTimes, useStyleParts,
  themeSupports, themeHides, Hairline, gtkMenusTheme, DenyView, ColorGridPicker, accentPresetPatch, accentCustomPatch, validHex, inkOn,
  WIDGET_COLORS, WIDGET_COLOR_NAMES, widgetColorChoice } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { GENERAL_SUPPORTS, WINDOWS_SUPPORTS } from '../../sdk/thememeta.js';
import { galleryEntry, themeIssueUrl } from '../../sdk/themegallery.js';
import {
  mergeStyles, styleCategories, stylesIn, styleCounts, categoryName, heroHalves, STYLE_FILTERS, PREVIEW_VIEWS, FICHA_TABS,
  chosenMode, modePatch, previewView, previewMode, catalogNotice, installErrorKey, repoName, gridMove, KNOWN_CATEGORIES,
} from '../../sdk/themecatalog.js';
import { Stack, Section, SettingRow, ValueRow, Note, PopUp, shade, tint } from './ui.jsx';
import { ThemeOptions, ThemeParts } from './ThemeExtras.jsx';
import { WindowPrefs } from './WindowPrefs.jsx';
import { BrowserFrameSettings } from './BrowserFrame.jsx';
import { subPage } from './subpage.js';

const GAP = 14;
const RING = '#ff3b6b';

// ---- data ----

// bumped when something here changes a style without changing this page's state (an install, Try Again, a removal)
const galleryRev = createStore(0);
// The style picked in the gallery, for the bar index.jsx keeps under the page (AppearanceBar): what it is and its
// buttons, in view however far down the page is. The hero at the top stays the style in use (GitHub #587), so this bar is
// where a picked style is applied, installed or opened, one that isn't installed too.
const chosen = createStore(null);          // { e, current } after a card was picked; null on a style's page and when leaving
const chosenApi = { ask: null, settings: null, key: '' };
// the input being handled is an AI agent's: Apply is the person's own (a final button), so a double click of an
// agent's on a card only picks it
const agentInput = () => { try { return typeof lord !== 'undefined' && typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting(); } catch (e) { return false; } };

export function AppearanceBar() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const c = useStore(chosen);
  if (!c) return null;
  const e = c.e;
  return (
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 12, paddingHorizontal: 20, paddingVertical: 10, backgroundColor: t.control }}>
      <Hairline edge="top" />
      <StylePicture e={e} w={64} h={36} radius={6} />
      <View style={{ flex: 1, minWidth: 120, flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 6 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 700, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{e.name}</Text>
        <Badges e={e} />
      </View>
      <StyleActions e={e} onAsk={(what) => chosenApi.ask && chosenApi.ask(e, what)} />
      <Button final={false} label={`⚙ ${tr('settings.appearance.styleSettings')}`} onClick={() => chosenApi.settings && chosenApi.settings(e)} />
      {e.failed ? <View style={{ width: '100%' }}><Failed e={e} current={c.current} /></View> : null}
    </View>
  );
}
// installs running: { [id]: 'download' | 'build' }, and their answers: { [id]: { ok, error } }
const installing = createStore({});
const answers = createStore({});

function versionOf() {
  try { return lordosVersion().version; } catch (e) { return ''; }
}
function versionText() {
  try { const v = lordosVersion(); return `${v.version}${v.channel ? ` · ${v.channel}` : ''}`; } catch (e) { return ''; }
}

// The installed styles as gallery entries, with what lord.themes.list says about a community style's origin.
function installedEntries() {
  const version = versionOf();
  let list = [];
  try { list = themes.list(); } catch (e) { list = []; }
  return list.map((t) => ({
    ...galleryEntry(t, { lordosVersion: version }), wallpaperId: t.wallpaperId || '', displayApps: !!t.displayApps,
    background: t.background === 'aquarium' ? 'aquarium' : '',     // theme.json "background" (sdk/thememeta.js): no wallpaper
    source: t.source || '', zipSha256: t.zipSha256 || '', installedVersion: t.installedVersion || '', revoked: t.revoked === true,
  }));
}

// The verified catalog (lord.themes.catalog): asked for once when the page opens (lord-server checks at most every 6
// hours), watched while a check runs. refresh(): the person's Refresh / Try Again.
function useCatalog() {
  const [state, setState] = useState(() => themes.catalog());
  const [tick, setTick] = useState(0);
  useEffect(() => { themes.catalogRefresh(false); setTick((n) => n + 1); }, []);
  useEffect(() => {
    const id = setInterval(() => {
      const next = themes.catalog();
      setState((old) => (JSON.stringify(old) === JSON.stringify(next) ? old : next));
      if (next && !next.busy) clearInterval(id);
    }, 900);
    return () => clearInterval(id);
  }, [tick]);
  return [state, () => { themes.catalogRefresh(true); setState(themes.catalog()); setTick((n) => n + 1); }];
}

function useStyles(catalog, lang) {
  useStore(galleryRev);
  return mergeStyles(installedEntries(), catalog, { lang, lordosVersion: versionOf() });
}

// A style's own wallpaper (theme.json "wallpaper": { "id" }, or the catalog's): { thumb, name } or null.
// A style whose background is the cube's live aquarium (theme.json "background": "aquarium") has none: the picture is a
// still of the same tank, rendered from LordOS's own scene.
const AQUARIUM_THUMB = 'asset:cube/aquarium-thumb.jpg';
function styleWallpaper(e) {
  if (e && e.background === 'aquarium') return { thumb: AQUARIUM_THUMB, name: tOptional('settings.appearance.aquariumName'), aquarium: true };
  const ref = themeWallpaperRef((e && (e.wallpaperId || e.catalogWallpaper)) || '');
  if (!ref) return null;
  if (ref.startsWith('cat:')) {
    const it = stillItems.find((x) => x.id === ref.slice(4));
    return it ? { thumb: stillThumb(it), name: tOptional(`settings.wallpaperItem.${it.id}`) || it.name || it.id } : null;
  }
  const w = (lordosWallpapers || []).find((x) => x.id === ref);
  // a bundled wallpaper's own translated name (shell.wallpaper.<id>, what Settings → Wallpaper shows), before the English one
  return w ? { thumb: wallpaperThumb(w), name: tOptional(`settings.wallpaperItem.${w.id}`) || (w.nameKey && tOptional(w.nameKey)) || w.name || w.id } : null;
}

// A style's real screenshot (the catalog's, checked by lord-server against its SHA-256): the path once it is here.
function useShot(e, half) {
  const want = !!(e && e.shots && e.shots[half]);
  const [path, setPath] = useState(() => (want ? themes.catalogShot(e.id, half) : null));
  useEffect(() => {
    if (!want) { setPath(null); return undefined; }
    let n = 0;
    const first = themes.catalogShot(e.id, half);
    setPath(first);
    if (first) return undefined;
    const id = setInterval(() => {
      const p = themes.catalogShot(e.id, half);
      if (p || ++n > 40) { clearInterval(id); if (p) setPath(p); }
    }, 1500);
    return () => clearInterval(id);
  }, [e && e.id, half, want]);
  return path;
}

// 0 → 1 while `on`, over ms (none with Reduce motion): the fan of a category's stack, a card's lift.
function useTween(on, ms = 170) {
  const [s] = useSettings();
  const [v, setV] = useState(on ? 1 : 0);
  const r = useRef({ v: on ? 1 : 0, id: 0 });
  useEffect(() => {
    const target = on ? 1 : 0;
    clearInterval(r.current.id);
    if (s.reduceMotion) { r.current.v = target; setV(target); return undefined; }
    const step = 16 / ms;
    r.current.id = setInterval(() => {
      const c = r.current;
      c.v = target > c.v ? Math.min(target, c.v + step) : Math.max(target, c.v - step);
      setV(c.v);
      if (c.v === target) clearInterval(c.id);
    }, 16);
    return () => clearInterval(r.current.id);
  }, [on]);
  return v;
}

// The width of a box after layout (the page column narrows with the window).
function useWidth(ref, fallback) {
  const [w, setW] = useState(fallback);
  useEffect(() => {
    const measure = () => {
      const n = ref.current;
      if (!n) return;
      const x = Math.round(lord.getLayout(n.id)[2]);
      if (x > 0) setW((old) => (Math.abs(x - old) > 1 ? x : old));
    };
    measure();
    const id = setTimeout(measure, 60);
    return () => clearTimeout(id);
  });
  return w;
}

// ---- actions ----

// Switches the style live; Settings comes back on this page in the new one. (QA Round 12 TL-1) The open windows'
// unsaved work comes along when their apps can carry it (the Text Editor's tabs); work that can't be carried (Photos'
// edit, a PDF's annotations, Databases' changes waiting for Apply) is listed first in UnsavedSheet, whose Switch anyway
// (discard) is the person's alone, never an AI agent's.
const unsavedAsk = createStore(null);      // { id, apps: [{ app, name, count }] } while the sheet asks
function apply(id, discard = false, asked = []) {
  if (!discard) {
    const apps = themes.unsavedWork();
    if (apps.length) { unsavedAsk.set({ id, apps }); return; }
  }
  wm.open('settings', { args: { section: 'appearance' } });
  if (themes.use(id, discard ? { discard: true } : undefined)) return;
  // not switched: what a window carries couldn't be written (a full disk, too large), so it is asked about like the rest
  // (after Switch anyway, only when that added an app the person wasn't shown; a refused style was already notified)
  const apps = themes.unsavedWork();
  if (apps.length && (!discard || apps.some((a) => !asked.some((b) => b.app === a.app)))) unsavedAsk.set({ id, apps });
}

function startInstall(e) {
  if (installing.get()[e.id]) return;
  installing.set((m) => ({ ...m, [e.id]: 'download' }));
  answers.set((m) => ({ ...m, [e.id]: null }));
  themes.installFromCatalog(e.id, (phase) => installing.set((m) => ({ ...m, [e.id]: phase }))).then((r) => {
    installing.set((m) => { const n = { ...m }; delete n[e.id]; return n; });
    answers.set((m) => ({ ...m, [e.id]: { ok: !!(r && r.ok), error: r && r.error, why: r && r.why } }));
    galleryRev.set((n) => n + 1);
  });
}

function Sheet({ children }) {
  return (
    <WindowSheet>
      <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }}>{children}</View>
    </WindowSheet>
  );
}

function capsText(tr, caps) {
  const list = (caps || []).map((c) => tr(`settings.style.cap.${c}`)).filter(Boolean);
  return list.length ? list.join(', ') : tr('settings.style.capsNone');
}

// The one-time confirmation before a community style first runs (lord.themes.trust, which a theme's code can't call).
function TrustSheet({ e, onDone }) {
  const { t: tr } = useLocale();
  return (
    <Sheet>
      {/* handsDeny: an AI agent never reads or answers this for the person (docs/HANDS.md) */}
      <DenyView handsDeny="never" style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }}>
        <ConfirmDialog cautious handsDeny="never" title={tr('settings.style.trustTitle')}
          detail={`${tr('settings.style.trustDetail', { name: e.name, author: e.author || tr('settings.style.unknownAuthor') })} ${tr('settings.style.trustCaps', { list: capsText(tr, e.caps) })}`}
          okLabel={tr('settings.style.trustOk')} onCancel={() => onDone(false)} onOk={() => onDone(themes.trust(e.id))} />
      </DenyView>
    </Sheet>
  );
}

// "Switch anyway?": the apps whose unsaved work a switch now would lose, one line per app. Cancel (the default, Enter and
// Escape) changes nothing; Switch anyway is destructive and final: an AI agent can neither press it nor answer it.
function UnsavedSheet({ ask }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  return (
    <Sheet>
      <ConfirmDialog destructive final handsDeny title={tr('settings.appearance.unsaved.title')} detail={tr('settings.appearance.unsaved.detail')}
        okLabel={tr('settings.appearance.unsaved.switch')} onCancel={() => unsavedAsk.set(null)}
        onOk={() => { unsavedAsk.set(null); apply(ask.id, true, ask.apps); }}>
        <View style={{ gap: 2, paddingVertical: 4 }}>
          {ask.apps.map((a) => (
            <Text key={a.app} style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>
              {a.name}
            </Text>
          ))}
        </View>
      </ConfirmDialog>
    </Sheet>
  );
}

function RemoveSheet({ e, onDone }) {
  const { t: tr } = useLocale();
  return (
    <Sheet>
      <ConfirmDialog destructive final title={tr('settings.style.removeTitle', { name: e.name })} detail={tr('settings.style.removeDetail')}
        okLabel={tr('settings.style.remove')} onCancel={() => onDone(false)}
        onOk={() => { const ok = themes.remove(e.id); galleryRev.set((n) => n + 1); onDone(ok); }} />
    </Sheet>
  );
}

// What a style offers: Apply / In use / Install / Update / Remove / withdrawn, with the install's progress and answer.
// Every one of these buttons is final (Hands: the person presses it). noApply: a gallery card's, without Apply and In
// use (picking the card brings them to the bar under the page)
function StyleActions({ e, small, noApply, onAsk }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const busy = useStore(installing)[e.id];
  const answer = useStore(answers)[e.id];
  const reason = e.revoked ? tr(`settings.appearance.reason.${e.revoked.reason || 'unknown'}`) : '';
  const row = [];
  if (busy) row.push(<Text key="busy" style={{ fontSize: typeScale.callout, color: t.textDim, textAlign: 'start' }}>{tr(busy === 'build' ? 'settings.appearance.building' : 'settings.appearance.downloading')}</Text>);
  else if (e.action === 'inUse') { if (!noApply) row.push(<Button key="use" small={small} primary disabled final label={tr('settings.style.inUse')} />); }
  else if (e.action === 'apply') { if (!noApply) row.push(<Button key="apply" small={small} primary final disabled={e.failed || !!e.needsLordOS} label={tr('settings.appearance.apply', { name: e.name })} onClick={() => onAsk('apply')} />); }
  else if (e.action === 'update') {
    if (!noApply) row.push(<Button key="apply" small={small} primary final disabled={e.failed} label={tr('settings.appearance.apply', { name: e.name })} onClick={() => onAsk('apply')} />);
    row.push(<Button key="update" small={small} final label={tr('settings.appearance.update', { version: e.catalogVersion })} onClick={() => startInstall(e)} />);
  } else if (e.action === 'install') row.push(<Button key="install" small={small} primary final label={tr('settings.appearance.install')} onClick={() => startInstall(e)} />);
  if (!busy && e.installed && e.user && !e.current) row.push(<Button key="remove" small={small} final destructive={e.action === 'revoked'} label={tr('settings.style.remove')} onClick={() => onAsk('remove')} />);
  return (
    <View style={{ gap: 6 }}>
      {row.length ? <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.s, alignItems: 'center' }}>{row}</View> : null}
      {e.action === 'revoked' ? <Note tone="error">{tr('settings.appearance.revokedHint', { reason })}</Note> : null}
      {e.action === 'blocked' && e.revoked ? <Note tone="error">{tr('settings.appearance.revokedBlocked', { reason })}</Note> : null}
      {e.action === 'blocked' && !e.revoked && e.needsLordOS ? <Note tone="warn">{tr('settings.style.needsLordOS', { version: e.needsLordOS })}</Note> : null}
      {e.action === 'unavailable' ? <Note>{tr('settings.appearance.unavailable')}</Note> : null}
      {answer && !answer.ok ? <Note tone="error">{tr(`settings.${installErrorKey(answer)}`)}</Note> : null}
      {answer && answer.ok && e.installed && !e.trusted ? <Note>{tr('settings.appearance.installedNote')}</Note> : null}
    </View>
  );
}

// "Couldn't start — back on ‹the one in use›" and Report.
function Failed({ e, current }) {
  const { t: tr } = useLocale();
  const [msg, setMsg] = useState(null);
  const report = () => setMsg(openUrl(themeIssueUrl({ theme: e, fallback: current, version: versionText() })) ? null : tr('settings.style.reportNoBrowser'));
  return (
    <View style={{ gap: 4 }}>
      <Note tone="error">{tr('settings.style.failed', { name: current ? current.name : '—' })}</Note>
      <View style={{ flexDirection: 'row', gap: spacing.s }}>
        <Button small label={tr('settings.style.report')} onClick={report} />
        {e.user ? <Button small label={tr('settings.style.retry')} onClick={() => { themes.retry(e.id); setMsg(null); galleryRev.set((n) => n + 1); }} /> : null}
      </View>
      {msg ? <Note tone="warn">{msg}</Note> : null}
    </View>
  );
}

// ---- pictures ----

// A desktop drawn from the style's wallpaper and its chrome (theme.json's sketch; Flow and Classic by id), dark or light.
function DrawnDesktop({ e, dark, w, h }) {
  const t = useTheme();
  const wall = styleWallpaper(e);
  const sk = e.id === 'default' ? { menubar: true, dock: true } : e.id === 'classic' ? { taskbar: true } : e.sketch || { menubar: true, dock: true };
  const k = w / 132;
  const glass = dark ? 'rgba(24,24,30,0.78)' : 'rgba(255,255,255,0.78)';
  const win = dark ? '#2a2a30' : '#ffffff', line = dark ? '#45454f' : '#d9d9e0';
  const left = (sk.rail ? 16 : 7) * k, top = ((sk.menubar ? 9 : 5) + (sk.pills ? 10 : 0)) * k, bottom = (sk.taskbar ? 13 : sk.dock ? 15 : 6) * k;
  return (
    <View style={{ width: w, height: h, overflow: 'hidden', direction: 'ltr',
      background: dark ? 'linear-gradient(160deg, #2b2d4a, #121218)' : 'linear-gradient(160deg, #cfe0ff, #eef1f7)' }}>
      {wall && wall.thumb ? <Image src={wall.thumb} style={{ position: 'absolute', left: 0, top: 0, width: w, height: h, objectFit: 'cover', opacity: dark ? 0.9 : 1 }} /> : null}
      {!dark ? <View style={{ position: 'absolute', left: 0, top: 0, width: w, height: h, backgroundColor: 'rgba(255,255,255,0.18)' }} /> : null}
      {sk.menubar ? <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: 6 * k, backgroundColor: glass }} /> : null}
      {sk.rail ? <View style={{ position: 'absolute', left: 3 * k, top: 3 * k, bottom: 3 * k, width: 10 * k, borderRadius: 3 * k, backgroundColor: glass }} /> : null}
      {sk.pills ? (
        <View style={{ position: 'absolute', left, top: (sk.menubar ? 9 : 4) * k, flexDirection: 'row', gap: 3 * k }}>
          {[t.accent, glass, glass].map((c, i) => <View key={i} style={{ width: 16 * k, height: 6 * k, borderRadius: 3 * k, backgroundColor: c }} />)}
        </View>
      ) : null}
      <View style={{ position: 'absolute', left: left + 6 * k, top: top + 4 * k, width: 64 * k, bottom: bottom + 6 * k, borderRadius: 4 * k, backgroundColor: win,
        boxShadow: `0 ${2 * k}px ${6 * k}px rgba(0,0,0,0.35)`, ...(sk.frame ? { border: `${Math.max(1, k)}px solid ${t.accent}` } : null) }}>
        <View style={{ flexDirection: 'row', gap: 2 * k, padding: 3 * k }}>
          {['#ff5f57', '#febc2e', '#28c840'].map((c) => <View key={c} style={{ width: 3 * k, height: 3 * k, borderRadius: 2 * k, backgroundColor: c }} />)}
        </View>
        <View style={{ marginLeft: 5 * k, height: 3 * k, width: 26 * k, borderRadius: 2 * k, backgroundColor: t.accent }} />
        <View style={{ marginLeft: 5 * k, marginTop: 3 * k, height: 2 * k, width: 40 * k, borderRadius: 1 * k, backgroundColor: line }} />
        <View style={{ marginLeft: 5 * k, marginTop: 2 * k, height: 2 * k, width: 32 * k, borderRadius: 1 * k, backgroundColor: line }} />
      </View>
      <View style={{ position: 'absolute', left: left + 76 * k, top: top + 14 * k, width: 38 * k, bottom: bottom + 10 * k, borderRadius: 4 * k, backgroundColor: win, opacity: 0.92,
        boxShadow: `0 ${2 * k}px ${6 * k}px rgba(0,0,0,0.3)` }} />
      {sk.dock ? <View style={{ position: 'absolute', left: 40 * k, right: 40 * k, bottom: 3 * k, height: 9 * k, borderRadius: 3 * k, backgroundColor: glass }} /> : null}
      {sk.taskbar ? <View style={{ position: 'absolute', left: 0, right: 0, bottom: 0, height: 10 * k, backgroundColor: glass }} /> : null}
    </View>
  );
}

// One half (or all) of a style's picture: its screenshot when it is here, else the drawn desktop. full: the whole
// picture's width; w: this part's; at: where it starts (the dark half shows the left of the dark picture, the light
// half the right of the light one).
function Half({ e, half, full, w, h, at }) {
  const shot = useShot(e, half);
  return (
    <View style={{ position: 'absolute', left: at, top: 0, width: w, height: h, overflow: 'hidden', direction: 'ltr' }}>
      <View style={{ position: 'absolute', left: -at, top: 0, width: full, height: h }}>
        {shot ? <Image src={shot} style={{ width: full, height: h, objectFit: 'cover' }} /> : <DrawnDesktop e={e} dark={half === 'dark'} w={full} h={h} />}
      </View>
    </View>
  );
}

// The style's picture, w × h: its halves side by side (split) or one of them. Always left to right: a picture.
function StylePicture({ e, mode = 'split', w, h, radius = 10, ring }) {
  const { t: tr } = useLocale();
  const halves = heroHalves(mode);
  const label = `${tr('settings.appearance.preview', { name: e.name })}: ${halves.map((x) => tr(x === 'dark' ? 'settings.appearance.previewDark' : 'settings.appearance.previewLight')).join(' | ')}`;
  return (
    <View accessibilityLabel={label} style={{ width: w, height: h, borderRadius: radius, overflow: 'hidden', direction: 'ltr', border: ring ? `2px solid ${ring}` : undefined }}>
      {halves.length === 1 ? <Half e={e} half={halves[0]} full={w} w={w} h={h} at={0} />
        : halves.map((half, i) => <Half key={half} e={e} half={half} full={w} w={w / 2} h={h} at={i * (w / 2)} />)}
      {halves.length === 2 ? <View style={{ position: 'absolute', left: w / 2 - 1, top: 0, width: 2, height: h, backgroundColor: 'rgba(255,255,255,0.75)' }} /> : null}
    </View>
  );
}

function Pill({ label, color, solid }) {
  return (
    <View style={{ paddingHorizontal: 7, height: 18, borderRadius: 6, justifyContent: 'center', backgroundColor: solid ? color : `${color}22` }}>
      <Text style={{ fontSize: 11, fontWeight: 700, color: solid ? '#fff' : color, whiteSpace: 'nowrap' }}>{label}</Text>
    </View>
  );
}

function Badges({ e }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  return (
    <>
      {e.official ? <Pill label={tr('settings.appearance.official')} color="#d9a400" /> : <Pill label={tr('settings.appearance.communityBadge')} color={tint.warn} />}
      {e.current ? <Pill label={tr('settings.style.inUse')} color={tint.ok} solid /> : null}
      {!e.installed && e.action !== 'unavailable' ? <Pill label={tr('settings.appearance.notInstalled')} color={t.textDim} /> : null}
      {e.action === 'revoked' || (e.action === 'blocked' && e.revoked) ? <Pill label={tr('settings.appearance.revoked')} color={tint.error} /> : null}
    </>
  );
}

function byline(tr, e, catName) {
  const cats = (e.official ? [tr('settings.appearance.category.official')] : [tr('settings.appearance.category.community')])
    .concat((e.categories || []).map(catName));
  const version = e.installed ? (e.installedVersion || e.version) : (e.catalogVersion || e.version);
  const author = [e.author || tr('settings.style.unknownAuthor'), e.organization && e.organization !== e.author ? e.organization : ''].filter(Boolean).join(', ');
  return tr('settings.appearance.byline', { author, categories: cats.join(' · '), version: version || '—' });
}

// ---- the hero ----

// view: the Preview ('dark' | 'light'), the page's (the cards show the same picture)
function Hero({ e, current, catName, view, onView, onSettings, onAsk }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const box = useRef(null);
  const width = useWidth(box, 900);
  const wide = width >= 760;
  const pw = Math.round(wide ? Math.min(560, width * 0.5) : width - 32), ph = Math.round(pw * 9 / 16);
  const wall = styleWallpaper(e);
  return (
    <View ref={box} style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 24, padding: 16, borderRadius: 14, backgroundColor: t.control, border: `1px solid ${t.separator}` }}>
      <StylePicture e={e} mode={previewMode(view)} w={pw} h={ph} ring={RING} />
      <View style={{ flex: 1, minWidth: 280, gap: 12 }}>
        <View style={{ gap: 4 }}>
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 8 }}>
            <Text style={{ fontSize: 22, fontWeight: 700, color: t.text, textAlign: 'start' }}>{e.name}</Text>
            <Badges e={e} />
          </View>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{byline(tr, e, catName)}</Text>
        </View>
        {e.description ? <Text style={{ fontSize: typeScale.callout, color: t.text, opacity: 0.85, lineHeight: 1.45, textAlign: 'start' }}>{e.description}</Text> : null}
        {e.points && e.points.length ? (
          <View style={{ gap: 2 }}>
            {e.points.map((p, i) => <Text key={i} style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{`• ${p}`}</Text>)}
          </View>
        ) : null}
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', justifyContent: 'space-between', gap: 10 }}>
          {/* only the pictures: the system's mode is in Style Settings → General (ModeCards) */}
          <Text style={{ fontSize: typeScale.callout, color: t.text, textAlign: 'start' }}>{tr('settings.appearance.viewLabel')}</Text>
          <Segmented small final={false} appearance="neutral" value={previewMode(view)} onChange={onView}
            options={PREVIEW_VIEWS.map((v) => [v, tr(v === 'light' ? 'settings.appearance.viewLight' : 'settings.appearance.viewDark')])} />
        </View>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12, padding: 10, borderRadius: 10, backgroundColor: t.hover }}>
          {wall && wall.thumb ? <Image src={wall.thumb} style={{ width: 72, height: 40, borderRadius: 6, objectFit: 'cover' }} /> : null}
          <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
            <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text, textAlign: 'start' }}>
              {wall && wall.aquarium ? tr('settings.appearance.themeAquarium') : wall ? tr('settings.appearance.themeWallpaper', { name: wall.name }) : tr('settings.appearance.themeWallpaperNone')}
            </Text>
            {wall && !wall.aquarium ? <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.35, textAlign: 'start' }}>{tr('settings.appearance.themeWallpaperHint')}</Text> : null}
          </View>
        </View>
        {e.failed ? <Failed e={e} current={current} /> : null}
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 10, alignItems: 'flex-start' }}>
          <StyleActions e={e} onAsk={onAsk} />
          <Button final={false} label={`⚙ ${tr('settings.appearance.styleSettings')}`} onClick={onSettings} />
        </View>
      </View>
    </View>
  );
}

// ---- install from a file ----

function InstallPanel({ onClose, onInstalled }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [picking, setPicking] = useState(false);
  const [state, setState] = useState(null);         // { busy } | { error, findings }
  const run = (path) => {
    if (!path) return;
    setState({ busy: true });
    themes.install(path).then((r) => {
      galleryRev.set((n) => n + 1);
      if (r && r.ok) { setState(null); onInstalled(r.id); return; }
      const findings = (r?.report?.findings || []).filter((f) => f && f.level === 'error').slice(0, 8);
      setState({ error: r?.error || 'start', findings });
    });
  };
  const drop = useFilesDrop({ accepts: (name) => /\.zip$/i.test(name), onDrop: ({ files }) => run(files[0]) });
  const checks = ['check1', 'check2', 'check3'];
  return (
    <View {...drop.props} style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 18, alignItems: 'center', padding: 18, borderRadius: 14, backgroundColor: t.control,
      border: `1px dashed ${RING}` }}>
      <View style={{ width: 64, height: 64, borderRadius: 14, alignItems: 'center', justifyContent: 'center', backgroundColor: `${RING}1f` }}>
        <Text style={{ fontSize: 28, color: RING }}>⇩</Text>
      </View>
      <View style={{ flex: 1, minWidth: 300, gap: 6 }}>
        <Text style={{ fontSize: 15, fontWeight: 700, color: t.text, textAlign: 'start' }}>{tr('settings.appearance.drop.title')}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.45, textAlign: 'start' }}>{tr('settings.appearance.drop.body')}</Text>
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 10, marginTop: 4 }}>
          <Button primary final={false} disabled={!!state?.busy} label={tr('settings.appearance.drop.choose')} onClick={() => { setState(null); setPicking(true); }} />
          <Button final={false} label={tr('settings.appearance.drop.cancel')} onClick={onClose} />
        </View>
        {state?.busy ? <Note>{tr('settings.style.installing')}</Note> : null}
        {state?.error ? (
          <View style={{ gap: 2 }}>
            <Note tone="error">{state.error === 'officialId' ? tr('settings.style.installOfficial') : tr('settings.style.installFailed')}</Note>
            {state.findings.length ? <Note>{tr('settings.style.installProblems')}</Note> : null}
            {state.findings.map((f, i) => (
              <Text key={i} style={{ fontSize: typeScale.caption, color: tint.error, textAlign: 'start', direction: 'ltr' }}>
                {`${f.file ? `${f.file}${f.line ? `:${f.line}` : ''}: ` : ''}${String(f.message || '').slice(0, 200)}`}
              </Text>
            ))}
          </View>
        ) : null}
      </View>
      <View style={{ flex: 1, minWidth: 240, gap: 8, padding: 12, borderRadius: 10, backgroundColor: t.hover }}>
        <Text style={{ fontSize: typeScale.caption, fontWeight: 700, color: t.text, textAlign: 'start' }}>{tr('settings.appearance.drop.before')}</Text>
        {checks.map((k) => <Text key={k} style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{`✓ ${tr(`settings.appearance.drop.${k}`)}`}</Text>)}
        <Text style={{ fontSize: typeScale.caption, color: tint.warn, textAlign: 'start' }}>{`! ${tr('settings.appearance.drop.warn')}`}</Text>
      </View>
      <FilesDropHint over={drop.over} title={tr('settings.appearance.drop.over')} />
      {picking ? (
        <Sheet>
          <FilePicker title={tr('settings.style.installPick')} filter={/\.zip$/i} onClose={() => setPicking(false)} onPick={(p) => { setPicking(false); run([].concat(p).filter(Boolean)[0]); }} />
        </Sheet>
      ) : null}
    </View>
  );
}

// ---- categories and cards ----

function CategoryStack({ cat, name, all, selected, lit, w, view, onOpen }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [hover, setHover] = useState(false);
  const f = useTween(hover || lit);
  const sw = Math.round((w - 24) * 0.66), sh = Math.round(sw * 9 / 16);
  const previews = cat.previews.map((id) => all.find((e) => e.id === id)).filter(Boolean);
  while (previews.length < 3 && previews.length) previews.push(previews[previews.length - 1]);
  // back to front: the third card, the second, the first (the one on top)
  const layers = [
    { x: 36 + 18 * f, y: 0 - 10 * f, r: 8 * f, o: 0.55 }, { x: 18 + 12 * f, y: 10 - 6 * f, r: 4 * f, o: 0.8 }, { x: 4, y: 22, r: 0, o: 1 },
  ];
  return (
    <View focusable onClick={onOpen} onKeyDown={(ev) => { if (ev.key === 'Enter' || ev.key === ' ') { onOpen(); return true; } return false; }}
      onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)} accessibilityRole="button" accessibilityLabel={name}
      style={{ width: w, padding: 12, gap: 10, borderRadius: 12, backgroundColor: hover ? t.hover : t.control,
        border: `1px solid ${selected || lit ? RING : t.separator}` }}>
      <View style={{ height: sh + 26, direction: 'ltr' }}>
        {previews.slice(0, 3).reverse().map((e, i) => (
          <View key={i} style={{ position: 'absolute', left: layers[i].x, top: layers[i].y, opacity: layers[i].o, transform: `rotate(${layers[i].r}deg)` }}>
            <StylePicture e={e} mode={previewMode(view)} w={sw} h={sh} radius={7} />
          </View>
        ))}
      </View>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Text style={{ fontSize: 14, fontWeight: 700, color: t.text, textAlign: 'start' }}>{name}</Text>
        {cat.isNew ? <Pill label={tr('settings.appearance.new')} color={RING} solid /> : null}
      </View>
      <Text style={{ fontSize: typeScale.caption, color: t.textDim, marginTop: -6, textAlign: 'start' }}>{tr('settings.appearance.styleCount', { count: cat.count })}</Text>
    </View>
  );
}

function StyleCard({ e, w, selected, lit, view, onPick, onAsk }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [hover, setHover] = useState(false);
  const f = useTween(hover || lit);
  const ph = Math.round(w * 9 / 16);
  const wall = styleWallpaper(e);
  // a double click on the picture or the name applies (an agent's only picks: Apply is the person's)
  const onDouble = () => { onPick(); if (!agentInput() && (e.action === 'apply' || e.action === 'update') && !e.failed && !e.needsLordOS) onAsk(e, 'apply'); };
  return (
    <View onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ width: w, marginTop: -6 * f, marginBottom: 6 * f, borderRadius: 12, overflow: 'hidden', backgroundColor: t.control,
        border: `2px solid ${selected || lit ? RING : t.separator}`, boxShadow: f ? `0 ${Math.round(16 * f)}px ${Math.round(36 * f)}px rgba(0,0,0,${0.45 * f})` : undefined }}>
      <View focusable onClick={onPick} onKeyDown={(ev) => { if (ev.key === 'Enter' || ev.key === ' ') { onPick(); return true; } return false; }}
        onDoubleClick={onDouble}
        accessibilityRole="button" accessibilityLabel={e.name} style={{ width: w - 4, height: ph }}>
        <StylePicture e={e} mode={previewMode(view)} w={w - 4} h={ph} radius={0} />
        {e.current ? <View style={{ position: 'absolute', top: 8, insetInlineEnd: 8 }}><Pill label={tr('settings.style.inUse')} color={tint.ok} solid /></View> : null}
      </View>
      <View style={{ padding: 10, paddingTop: 8, gap: 4 }}>
        {/* the name and its line pick the card too (no label over the picture says to click it, #530); its buttons don't */}
        <View onClick={onPick} onDoubleClick={onDouble} style={{ gap: 4 }}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
          <Text style={{ fontSize: 14, fontWeight: 700, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{e.name}</Text>
          {e.official ? <Text accessibilityLabel={tr('settings.appearance.official')} style={{ fontSize: 12, color: '#d9a400' }}>★</Text> : null}
        </View>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>
          {wall && wall.aquarium ? tr('settings.appearance.cardLineAquarium', { author: e.author || tr('settings.style.unknownAuthor') })
            : wall ? tr('settings.appearance.cardLine', { author: e.author || tr('settings.style.unknownAuthor'), wallpaper: wall.name }) : (e.author || tr('settings.style.unknownAuthor'))}
        </Text>
        </View>
        {/* the picked card's buttons are the bar's under the page (AppearanceBar: Apply and Style Settings, GitHub #530);
            another community card keeps its Install, Update and Remove here, never a second Apply */}
        {!selected && e.community && (e.action === 'install' || e.action === 'update' || e.action === 'revoked' || e.action === 'blocked' || e.installed)
          ? <StyleActions e={e} small noApply onAsk={(a) => onAsk(e, a)} /> : null}
      </View>
    </View>
  );
}

// A grid of focusable cards with the arrow keys.
function useGridKeys(count, cols, open) {
  const [lit, setLit] = useState(-1);
  const keys = (ev) => {
    if (ev.key === 'Enter' || ev.key === ' ') { if (lit >= 0) { open(lit); return true; } return false; }
    if (!['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Home', 'End'].includes(ev.key)) return false;
    setLit(gridMove(lit, count, cols, ev.key, direction() === 'rtl'));
    return true;
  };
  return { lit, keys, clear: () => setLit(-1) };
}

// ---- the style's page ("ficha") ----

function ModeCards({ e }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const chosen = chosenMode(s);
  const pick = (m) => {
    const now = new Date();
    let sun = null;
    try { sun = sunTimes(now); } catch (err) { sun = null; }
    set(modePatch(m, now.getHours() * 60 + now.getMinutes(), sun));
  };
  return (
    <Section title={tr('settings.mode')} footer={chosen === 'auto' ? tr('settings.appearance.mode.autoHint') : undefined}>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 16, paddingVertical: spacing.m, justifyContent: 'center' }}>
        {[['dark', 'dark'], ['light', 'light'], ['auto', 'split']].map(([m, pic]) => (
          <View key={m} focusable onClick={() => pick(m)} onKeyDown={(ev) => { if (ev.key === 'Enter' || ev.key === ' ') { pick(m); return true; } return false; }}
            accessibilityRole="radio" accessibilityState={{ checked: chosen === m }} style={{ alignItems: 'center', gap: 8 }}>
            <StylePicture e={e} mode={pic} w={176} h={99} radius={9} ring={chosen === m ? RING : 'transparent'} />
            <Text style={{ fontSize: typeScale.callout, fontWeight: chosen === m ? 700 : 400, color: t.text }}>
              {m === 'auto' ? tr('settings.appearance.mode.auto') : tr(`settings.${m}`)}
            </Text>
          </View>
        ))}
      </View>
    </Section>
  );
}

// A round swatch of the accent and widget rows: a colour (or none: a dashed ring, "Automatic"), checked with a dot.
function Swatch({ color, on, label, onPick, plus = false }) {
  const t = useTheme();
  const keys = (ev) => { if (ev.key === 'Enter' || ev.key === ' ') { onPick(); return true; } return false; };
  return (
    <View focusable onClick={onPick} onKeyDown={keys} accessibilityRole="radio" accessibilityLabel={label} accessibilityState={{ checked: !!on }}
      style={{ width: 20, height: 20, borderRadius: 10, alignItems: 'center', justifyContent: 'center',
        ...(color ? { background: `linear-gradient(180deg, ${shade(color, 1.15)}, ${color})`, boxShadow: '0 1px 2px rgba(0,0,0,0.25)' }
          : { border: `1.5px dashed ${t.textDim}` }) }}>
      {on ? <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: color ? inkOn(color) : t.text }} />
        : plus ? <Text style={{ fontSize: 14, lineHeight: 16, fontWeight: 600, color: color ? inkOn(color) : t.textDim }}>+</Text> : null}
    </View>
  );
}

// Accent color: the style's presets and, for a style that lists "accentCustom" (GitHub #481), a "+" swatch for a colour
// of one's own (settings.accentCustom, sdk/stylecolorsmodel.js), which opens the picker under the row. A preset clears it.
function AccentRows({ e }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const custom = themeSupports(e, 'accentCustom');
  const mine = custom && validHex(s.accentCustom) ? s.accentCustom.toLowerCase() : null;
  const [open, setOpen] = useState(false);
  return (
    <>
      <SettingRow label={tr('shell.cc.accent')}>
        <View style={{ flexDirection: 'row', gap: spacing.s, direction: 'ltr' }}>
          {Object.entries(t.accents || {}).map(([name, c]) => (
            <Swatch key={name} color={c} label={name} on={!mine && (s.accent || t.accentName) === name} onPick={() => set(accentPresetPatch(name))} />
          ))}
          {custom ? <Swatch color={mine} plus on={!!mine && !open} label={tr('settings.appearance.accentCustom')} onPick={() => setOpen(!open)} /> : null}
        </View>
      </SettingRow>
      {custom && open ? (
        <View style={{ paddingHorizontal: 14, paddingVertical: 10 }}>
          <ColorGridPicker value={mine || t.accent} label={tr('settings.appearance.accentPicker')} hexLabel={tr('settings.appearance.accentHex')}
            useLabel={tr('settings.appearance.accentUse')} onPick={(hex) => { const p = accentCustomPatch(hex); if (p) set(p); }} />
        </View>
      ) : null}
    </>
  );
}

// Widgets color (GitHub #481, a style that lists "widgetColor"): Automatic (the cards as they always were), the accent,
// or one of nine colours; a widget's own colour from its right-click menu comes first (sdk/deskwidgets.jsx).
function WidgetColorRow() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const cur = widgetColorChoice(s.widgetColor);
  return (
    <SettingRow label={tr('settings.appearance.widgetColor')} hint={tr('settings.appearance.widgetColorHint')}>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: spacing.s, direction: 'ltr', justifyContent: 'flex-end' }}>
        <Swatch color={null} on={!cur} label={tr('settings.appearance.mode.auto')} onPick={() => set({ widgetColor: null })} />
        <Swatch color={t.accent} on={cur === 'accent'} label={tr('shell.widgets.color.accent')} onPick={() => set({ widgetColor: 'accent' })} />
        {WIDGET_COLOR_NAMES.map((n) => (
          <Swatch key={n} color={WIDGET_COLORS[n]} on={cur === n} label={tr(`shell.widgets.color.${n}`)} onPick={() => set({ widgetColor: n })} />
        ))}
      </View>
    </SettingRow>
  );
}

function GeneralTab({ e }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const wall = styleWallpaper(e);
  return (
    <Stack gap={16}>
      <ModeCards e={e} />
      <Section>
        {themeSupports(e, 'accent') ? <AccentRows e={e} /> : null}
        {themeSupports(e, 'transparency') ? (
          <SettingRow label={tr('settings.effects')} hint={tr('settings.effectsHint')}>
            <Toggle small on={s.effects} onChange={(effects) => set({ effects })} />
          </SettingRow>
        ) : null}
        {themeSupports(e, 'widgetColor') ? <WidgetColorRow /> : null}
        <SettingRow label={tr('settings.reduceMotion')} hint={tr('settings.reduceMotionHint')}>
          <Toggle small on={!!s.reduceMotion} onChange={(reduceMotion) => set({ reduceMotion })} />
        </SettingRow>
        <SettingRow label={wall && wall.aquarium ? tr('settings.appearance.themeAquarium') : wall ? tr('settings.appearance.themeWallpaper', { name: wall.name }) : tr('settings.appearance.themeWallpaperNone')}
          hint={wall && !wall.aquarium ? tr('settings.appearance.themeWallpaperHint') : undefined}>
          {wall && wall.thumb ? <Image src={wall.thumb} style={{ width: 64, height: 36, borderRadius: 6, objectFit: 'cover' }} /> : null}
          <Button small final={false} label={tr('settings.section.wallpaper')} onClick={() => wm.open('settings', { args: { section: 'wallpaper' } })} />
        </SettingRow>
      </Section>
      <Section footer={tr('settings.scrollBarsHint')}>
        <SettingRow label={tr('settings.scrollBars')}>
          <PopUp width={170} value={s.scrollBars || 'auto'} onChange={(scrollBars) => set({ scrollBars })}
            options={[['auto', tr('settings.scrollBarsAuto')], ['scrolling', tr('settings.scrollBarsScrolling')], ['always', tr('settings.scrollBarsAlways')]]} />
        </SettingRow>
      </Section>
      <HiddenNote e={e} keys={GENERAL_SUPPORTS} />
      <Note>{tr('settings.appearance.systemWide')}</Note>
    </Stack>
  );
}

// Under a tab that left rows out because the style doesn't follow them (theme.json "supports"): says why, so a missing
// switch isn't taken for a bug. A style that says nothing (a community one made before 0.8.9.6.3) gets the other text.
function HiddenNote({ e, keys }) {
  const { t: tr } = useLocale();
  if (!themeHides(e, keys).length) return null;
  return <Note>{tr(Array.isArray(e.supports) ? 'settings.appearance.hiddenSome' : 'settings.appearance.hiddenUndeclared', { name: e.name })}</Note>;
}

function WindowsTab({ e }) {
  return (
    <Stack gap={16}>
      <WindowPrefs theme={e} size={themeSupports(e, 'windowButtonSize')} tiling={themeSupports(e, 'windowMenuTiling')} gtkMenus={gtkMenusTheme(e)}
        focusBorder={themeSupports(e, 'focusBorder')} />
      {themeSupports(e, 'browserTabs') ? <BrowserFrameSettings /> : null}
      <HiddenNote e={e} keys={WINDOWS_SUPPORTS} />
    </Stack>
  );
}

function OwnTab({ e }) {
  const { t: tr } = useLocale();
  const parts = useStyleParts();
  if (!e.installed) return <Note>{tr('settings.appearance.ownNotInstalled', { name: e.name })}</Note>;
  const has = (e.options && e.options.length) || e.displayApps || (e.current && parts.length);
  if (!has) return <Note>{tr('settings.appearance.noOptions', { name: e.name })}</Note>;
  return (
    <Stack gap={16}>
      <Note>{tr('settings.appearance.ownHint', { name: e.name })}</Note>
      <ThemeOptions theme={e} title={tr('settings.appearance.tab.own', { name: e.name })} />
      {e.current ? <ThemeParts /> : null}
    </Stack>
  );
}

function AboutTab({ e, catName }) {
  const { t: tr } = useLocale();
  const repo = repoName(e);
  const cats = (e.official ? [tr('settings.appearance.category.official')] : [tr('settings.appearance.category.community')]).concat((e.categories || []).map(catName));
  return (
    <Section footer={e.official ? tr('settings.appearance.about.verified') : `${tr('settings.appearance.about.isolated')}. ${e.user ? tr('settings.style.rescueHint') : ''}`}>
      <ValueRow label={tr('settings.style.author')} value={e.author || tr('settings.style.unknownAuthor')} />
      {e.organization ? <ValueRow label={tr('settings.style.organization')} value={e.organization} /> : null}
      {e.email ? <ValueRow label={tr('settings.style.email')} value={e.email} /> : null}
      <ValueRow label={tr('settings.style.license')} value={e.license || tr('settings.style.notStated')} />
      <ValueRow label={tr('settings.style.versionLabel')} value={(e.installed ? e.installedVersion || e.version : e.catalogVersion || e.version) || tr('settings.style.notStated')} />
      {e.minLordOS ? <ValueRow label={tr('settings.style.requires')} value={tr('settings.style.requiresValue', { version: e.minLordOS })} /> : null}
      <ValueRow label={tr('settings.appearance.about.categories')} value={cats.join(', ')} />
      {repo ? (
        <ValueRow label={tr('settings.appearance.about.repo')} value={repo}>
          {e.repo ? <Button small final={false} label={tr('settings.appearance.about.open')} onClick={() => openUrl(e.repo)} /> : null}
        </ValueRow>
      ) : null}
      <ValueRow label={tr('settings.appearance.about.status')} value={e.official ? tr('settings.appearance.about.verified') : tr('settings.appearance.about.isolated')} />
      {e.user ? <ValueRow label={tr('settings.style.capsLabel')} value={capsText(tr, e.caps)} /> : null}
      {e.user ? <ValueRow label={tr('settings.appearance.about.source')} value={tr(e.source === 'catalog' ? 'settings.appearance.about.sourceCatalog' : 'settings.appearance.about.sourceFile')} /> : null}
    </Section>
  );
}

function Ficha({ e, current, catName, onBack, onAsk }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [tab, setTab] = useState('general');
  useKeyboard((ev) => { if (ev.key === 'Escape') onBack(); });
  return (
    <View style={{ gap: 18 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
        <View focusable onClick={onBack} onKeyDown={(ev) => { if (ev.key === 'Enter' || ev.key === ' ') { onBack(); return true; } return false; }}
          style={{ flexDirection: 'row', alignItems: 'center', gap: 4, paddingHorizontal: 8, paddingVertical: 4, marginInlineStart: -8, borderRadius: 6 }}>
          <Text style={{ fontSize: 17, color: t.accent, transform: direction() === 'rtl' ? 'scaleX(-1)' : undefined }}>‹</Text>
          <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.accent }}>{tr('settings.appearance.back')}</Text>
        </View>
        <Text style={{ fontSize: typeScale.callout, color: t.textDim }}>›</Text>
        <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text }}>{e.name}</Text>
      </View>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 18, padding: 14, borderRadius: 14, backgroundColor: t.control, border: `1px solid ${t.separator}` }}>
        <StylePicture e={e} w={240} h={135} radius={9} />
        <View style={{ flex: 1, minWidth: 260, gap: 6 }}>
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 8 }}>
            <Text style={{ fontSize: 22, fontWeight: 700, color: t.text, textAlign: 'start' }}>{e.name}</Text>
            <Badges e={e} />
          </View>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{byline(tr, e, catName)}</Text>
          {e.description ? <Text style={{ fontSize: typeScale.callout, color: t.text, opacity: 0.85, lineHeight: 1.45, textAlign: 'start' }}>{e.description}</Text> : null}
          {e.failed ? <Failed e={e} current={current} /> : null}
          <StyleActions e={e} small onAsk={onAsk} />
        </View>
      </View>
      <View style={{ flexDirection: 'row' }}>
        <Segmented final={false} appearance="neutral" value={tab} onChange={setTab}
          options={FICHA_TABS.map((k) => [k, tr(`settings.appearance.tab.${k}`, { name: e.name })])} />
      </View>
      {tab === 'general' ? <GeneralTab e={e} /> : tab === 'windows' ? <WindowsTab e={e} /> : tab === 'own' ? <OwnTab e={e} /> : <AboutTab e={e} catName={catName} />}
    </View>
  );
}

// ---- the page ----

export function Appearance() {
  const t = useTheme();
  const { t: tr, lang } = useLocale();
  const [cat, refreshCatalog] = useCatalog();
  const catalog = cat && cat.catalog ? cat.catalog : null;
  const all = useStyles(catalog, lang);
  const view = useStore(subPage);                   // 'style:<id>' (a style's page), 'cat:<id>' (a category), or null
  const [query, setQuery] = useState('');
  const [filter, setFilter] = useState('all');
  const [selected, setSelected] = useState(null);
  const [panel, setPanel] = useState(false);
  const [asking, setAsking] = useState(null);       // { e, what: 'trust' | 'remove' }
  const unsavedNow = useStore(unsavedAsk);
  useEffect(() => () => unsavedAsk.set(null), []);
  // the hero's Preview (and the cards'): opens on the mode in use, and again when it or the style in use changes; it
  // never changes the mode
  const [settingsNow] = useSettings();
  const [preview, setPreview] = useState(() => previewView(settingsNow));
  const page = useRef(null);
  const width = useWidth(page, 900);
  const catList = catalog && Array.isArray(catalog.categories) ? catalog.categories : KNOWN_CATEGORIES.map((id) => ({ id }));
  const catName = (id) => categoryName(catList.find((c) => c.id === id) || { id }, lang, tOptional);
  const current = all.find((e) => e.current) || null;
  // the hero is the style in use, with its Style Settings, until another is applied; a picked card goes to the bar
  // under the page and never takes its place (GitHub #587)
  const hero = current || all[0] || null;
  const picked = (selected && all.find((e) => e.id === selected)) || null;
  const heroKey = hero ? `${hero.id}\u0000${hero.current ? 1 : 0}\u0000${hero.defaultMode || ''}` : '';
  useEffect(() => { setPreview(previewView(settingsNow, hero)); }, [settingsNow.mode, settingsNow.modeAuto, heroKey]);
  const category = typeof view === 'string' && view.startsWith('cat:') ? view.slice(4) : null;
  const styleId = typeof view === 'string' && view.startsWith('style:') ? view.slice(6) : null;
  const ficha = styleId ? all.find((e) => e.id === styleId) : null;
  const opts = { query, filter, catName };
  const cats = styleCategories(all, catalog, opts);
  const shown = stylesIn(all, category, opts);
  const counts = styleCounts(all, query, catName);
  // the categories' box: 14 px of padding and a 1 px border on each side, and one more px for useWidth, which keeps a
  // width within 1 px of the last (QA 228: the border was left out and two cards that fit took a row each)
  const catRow = width - 2 * 14 - 2 * 1 - 1;
  const catFit = Math.max(1, Math.floor((catRow + GAP) / (220 + GAP)));
  const stackW = Math.max(200, Math.floor((catRow - GAP * (catFit - 1)) / catFit));
  const cols = Math.max(1, Math.floor((width + 18) / (260 + 18)));
  const cardW = Math.floor((width - 18 * (cols - 1)) / cols);
  const grid = useGridKeys(shown.length, cols, (i) => shown[i] && setSelected(shown[i].id));
  const catCols = Math.max(1, Math.floor((catRow + GAP) / (stackW + GAP)));
  const catKeys = useGridKeys(cats.length, catCols, (i) => cats[i] && subPage.set(`cat:${cats[i].id}`));
  const notice = catalogNotice(cat);
  const ask = (e, what) => {
    if (what === 'apply') { if (e.user && !e.trusted) setAsking({ e, what: 'trust' }); else apply(e.id); }
    else setAsking({ e, what });
  };
  const sheets = asking ? (asking.what === 'trust'
    ? <TrustSheet e={asking.e} onDone={(ok) => { const id = asking.e.id; setAsking(null); galleryRev.set((n) => n + 1); if (ok) apply(id); }} />
    : <RemoveSheet e={asking.e} onDone={(ok) => { setAsking(null); if (ok && styleId === asking.e.id) subPage.set(null); }} />)
    : unsavedNow ? <UnsavedSheet ask={unsavedNow} /> : null;

  // the bar under the page follows the picked style (not the one merely in use), and goes on a style's own page
  useEffect(() => {
    chosenApi.ask = ask;
    chosenApi.settings = (e) => subPage.set(`style:${e.id}`);
    const e = ficha ? null : picked;
    const key = e ? [e.id, e.name, e.action, !!e.current, !!e.failed, !!e.trusted, !!e.installed, e.needsLordOS || '', e.catalogVersion || '', e.revoked ? 1 : 0].join('\u0000') : '';
    if (key !== chosenApi.key) { chosenApi.key = key; chosen.set(e ? { e, current } : null); }
  });
  useEffect(() => () => { chosenApi.key = ''; chosenApi.ask = null; chosen.set(null); }, []);

  if (ficha) {
    return (
      <Stack>
        <Ficha e={ficha} current={current} catName={catName} onBack={() => subPage.set(category ? `cat:${category}` : null)} onAsk={(what) => ask(ficha, what)} />
        {sheets}
      </Stack>
    );
  }
  if (!hero) return <Stack><Note>{tr('settings.style.noneHere')}</Note></Stack>;
  const empty = !shown.length ? (query.trim() ? tr('settings.style.noMatch', { query: query.trim() }) : tr('settings.style.noneHere')) : '';
  return (
    <Stack gap={22}>
      <View ref={page}>
        <Hero e={hero} current={current} catName={catName} view={preview} onView={setPreview} onSettings={() => subPage.set(`style:${hero.id}`)} onAsk={(what) => ask(hero, what)} />
      </View>
      {/* a category's page: the hero stays on top, then the category and its grid */}
      {category ? null : (
        <>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 12 }}>
        <SearchField value={query} onChange={(q) => { setQuery(q); grid.clear(); }} placeholder={tr('settings.appearance.search')} style={{ flex: 1, minWidth: 260 }} />
        <Segmented small final={false} appearance="neutral" value={filter} onChange={(f) => { setFilter(f); grid.clear(); }}
          options={STYLE_FILTERS.map((f) => [f, tr('settings.appearance.filterCount', { label: tr(`settings.style.filter.${f}`), count: counts[f] })])} />
        {lord.themes.install ? <Button final={false} label={`⇪ ${tr('settings.appearance.installFile')}`} onClick={() => setPanel((p) => !p)} /> : null}
      </View>
      {panel ? <InstallPanel onClose={() => setPanel(false)} onInstalled={(id) => { setPanel(false); setSelected(id); }} /> : null}
      {notice ? (
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: spacing.s }}>
          <Note tone={notice === 'none' || notice === 'stale' ? 'warn' : undefined}>{tr(`settings.appearance.catalog.${notice}`)}</Note>
          {notice !== 'loading' ? <Button small final={false} label={tr(notice === 'expired' ? 'settings.appearance.catalog.refresh' : 'settings.style.retry')} onClick={refreshCatalog} /> : null}
        </View>
      ) : null}
      <View style={{ gap: 10 }}>
        <View style={{ flexDirection: 'row', alignItems: 'baseline', justifyContent: 'space-between', gap: 10 }}>
          <Text style={{ fontSize: 14, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('settings.appearance.categories')}</Text>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'end' }}>
            {tr('settings.appearance.categoriesCount', { styles: tr('settings.appearance.styleCount', { count: all.length }), categories: tr('settings.appearance.categoryCount', { count: cats.length }) })}
          </Text>
        </View>
        <View focusable={cats.length > 0} focusRing={false} onKeyDown={catKeys.keys} onBlur={catKeys.clear}
          style={{ flexDirection: 'row', flexWrap: 'wrap', gap: GAP, padding: 14, borderRadius: 14, backgroundColor: t.hover, border: `1px solid ${t.separator}` }}>
          {cats.map((c, i) => (
            <CategoryStack key={c.id} cat={c} all={all} w={stackW} view={preview} selected={category === c.id} lit={catKeys.lit === i}
              name={c.kind === 'flag' ? tr(`settings.appearance.category.${c.id}`) : catName(c.id)} onOpen={() => subPage.set(`cat:${c.id}`)} />
          ))}
        </View>
      </View>
        </>
      )}
      <View style={{ gap: 14 }}>
        {category ? (
          <View style={{ gap: 10 }}>
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
              <View focusable onClick={() => subPage.set(null)} onKeyDown={(ev) => { if (ev.key === 'Enter' || ev.key === ' ') { subPage.set(null); return true; } return false; }}
                style={{ flexDirection: 'row', alignItems: 'center', gap: 4, paddingHorizontal: 8, paddingVertical: 4, marginInlineStart: -8, borderRadius: 6 }}>
                <Text style={{ fontSize: 17, color: t.accent, transform: direction() === 'rtl' ? 'scaleX(-1)' : undefined }}>‹</Text>
                <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.accent }}>{tr('settings.appearance.allCategories')}</Text>
              </View>
              <Text style={{ fontSize: typeScale.callout, color: t.textDim }}>›</Text>
              <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text }}>{category === 'official' || category === 'community' ? tr(`settings.appearance.category.${category}`) : catName(category)}</Text>
            </View>
            <View style={{ padding: 16, borderRadius: 14, backgroundColor: t.control, border: `1px solid ${t.separator}`, gap: 4 }}>
              <Text style={{ fontSize: 22, fontWeight: 700, color: t.text, textAlign: 'start' }}>{category === 'official' || category === 'community' ? tr(`settings.appearance.category.${category}`) : catName(category)}</Text>
              <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tOptional(`settings.appearance.blurb.${category}`) || tr('settings.appearance.blurb.other')}</Text>
            </View>
          </View>
        ) : (
          <Text style={{ fontSize: 14, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('settings.appearance.allCategories')}</Text>
        )}
        <View focusable={shown.length > 0} focusRing={false} onKeyDown={grid.keys} onBlur={grid.clear}
          style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 18, paddingTop: 6 }}>
          {shown.map((e, i) => (
            <StyleCard key={e.id} e={e} w={cardW} view={preview} selected={(picked || hero).id === e.id} lit={grid.lit === i} onPick={() => setSelected(e.id)} onAsk={ask} />
          ))}
          {empty ? <Text style={{ flex: 1, paddingVertical: spacing.l, fontSize: typeScale.callout, color: t.textDim, textAlign: 'center' }}>{empty}</Text> : null}
        </View>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'start' }}>{tr('settings.appearance.catalog.privacy')}</Text>
      </View>
      {sheets}
    </Stack>
  );
}
