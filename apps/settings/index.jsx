// Settings — the window (a 220 px sidebar with a search field, the user card and colored section
// icons, and the open page under a title bar) plus the appearance, language and region,
// keyboard, themes and session pages. The other pages are in their own files; all of them are built
// from ./ui.jsx (docs/DESIGN.md, "Settings"); the wallpaper page is ./WallpaperGallery.jsx.
import { settingsPageDeny, settingsPageNever } from '../../sdk/handsdeny.js';
import { BatterySettings } from './Battery.jsx';
import {
  View, Text, useTheme, useSettings, shortcutList, shortcutsRev, shortcutWords, themes, session, keyboard, admin, languages, setLanguage, useLocale,
  reloadCatalogs, refreshRegion, tOptional, statusText, fs, useStore, Toggle, Button, TextInput, ScrollView, SearchField, Hairline, useSystemInfo, useAppWindow, useVisitHistory, useTrackpads,
  spacing, typeScale, registerDockActions, hasTouchpad, errorText, wm, Segmented, osk, handsEvent,
  restoreMode, setRestoreMode, restoreBrowsers, setRestoreBrowsers, preferredLanguages, setPreferredLanguages, LANGUAGE_NAMES, LanguagePicker, Overlay, regionOf, localeOf, regionLabel, uiLanguageName, compareNames,
  useSidebar, SidebarToggle, SidebarOverlay, battery, deviceList, SkinRegion, useSkin, useSkinned, openUrl, direction,
  SettingsMenu, SettingsMenuRows, SettingsMenuPage, SettingsMenuBack, useSettingsMenuColumn, useKeyboard, windowSheetCount, popupOpen,
  DenyView, ConfirmDialog, WindowSheet, formatNumber, ime, settings, useLauncherApps, shortAppName, loginAppItems, withoutLoginApp } from '@lordos/sdk';
import { settingsViewModel } from './skinmodel.js';
import { LANGUAGE_REQUEST_URL, followRegion, shippedCount, positionOf, canRemove, canPromote, canMove, promoted, moved, removed, added } from './langmodel.js';
import { pageEvent, searchEvent } from './handseventsmodel.js';
import { handsLast, handsPlaceFor } from './handsnav.js';
import { isHandsPlace } from './handspagemodel.js';
import { useEffect, useMemo, useRef, useState } from 'react';
import { SoundSettings } from './Sound.jsx';
import { SharingSettings } from './Sharing.jsx';
import { CloudSettings, CloudHeaderAction, CloudSheets } from './Cloud.jsx';
import { UsersSettings, UserAvatar } from './Users.jsx';
import { NetworkSettings } from './Network.jsx';
import { General, Updates } from './General.jsx';
import { ClipboardSettings } from './Clipboard.jsx';
import { PrivacySettings } from './Privacy.jsx';
import { PrintersSettings } from './Printers.jsx';
import { TrackpadSettings } from './Trackpad.jsx';
import { DockSettings } from './Dock.jsx';
import { Appearance, AppearanceBar } from './Appearance.jsx';   // (0.8.9.6.3) Appearance: the styles gallery, the catalog, each style's page
import { WallpaperGallery } from './WallpaperGallery.jsx';
import { subPage, placeOf, splitPlace } from './subpage.js';   // Wallpaper: the gallery (0.8.9.6.2)
import { SwitcherSettings } from './Switcher.jsx';
import { GlobalShortcutsSettings } from './GlobalShortcuts.jsx';
import { AppShortcutsSettings } from './AppShortcuts.jsx';
// hardware pages (docs/SETTINGS.md)
import { DisplaysSettings } from './Displays.jsx';
import { BluetoothSettings } from './Bluetooth.jsx';
import { PowerSettings } from './Power.jsx';
import { CoolingSettings } from './Cooling.jsx';
import { AISettings } from './AI.jsx';
import { SpellingSettings } from './Spelling.jsx';
import { NotificationsSettings } from './Notifications.jsx';
import { DateTimeSettings } from './DateTime.jsx';
import { DefaultAppsSettings } from './DefaultApps.jsx';
import { WebAppsSettings } from './WebApps.jsx';
import { FlatpakSettings } from './Flatpak.jsx';
import { AndroidSettings } from './Android.jsx';
import { FirmwareSettings } from './Firmware.jsx';
import { GpusSettings, anyGpus } from './Gpus.jsx';
import { Stack, Section, SettingRow, ValueRow, Badge, Note, Message, Actions, PopUp, popUpShown } from './ui.jsx';
import { SIDE_AT, SIDE_W } from './pagewidth.js';
import { foldSearch, sectionWords, searchPlace } from './searchmodel.js';
import { sectionIcon, linkPlace, visitOf } from './menumodel.js';
import { useSectionMenu, menuLast, sectionHome } from './menus.jsx';
import { SETTINGS_GROUPS } from './skinmodel.js';
import { layoutWords, rowMatches } from './kbsearchmodel.js';

export function Icon({ size: s }) {
  const dark = '#3b3e46';
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, background: 'linear-gradient(180deg, #c4c8d0, #6c717c)',
      boxShadow: `0 ${s * 0.04}px ${s * 0.12}px rgba(0,0,0,0.35)`, overflow: 'hidden' }}>
      <View style={{ position: 'absolute', left: s * 0.44, top: s * 0.14, width: s * 0.12, height: s * 0.72, borderRadius: s * 0.04, backgroundColor: dark }} />
      <View style={{ position: 'absolute', left: s * 0.14, top: s * 0.44, width: s * 0.72, height: s * 0.12, borderRadius: s * 0.04, backgroundColor: dark }} />
      <View style={{ position: 'absolute', left: s * 0.21, top: s * 0.21, width: s * 0.58, height: s * 0.58, borderRadius: s * 0.29, backgroundColor: dark }} />
      <View style={{ position: 'absolute', left: s * 0.36, top: s * 0.36, width: s * 0.28, height: s * 0.28, borderRadius: s * 0.14,
        background: 'linear-gradient(180deg, #e5e7eb, #9ca3af)' }} />
    </View>
  );
}

// List with search (time zones, regions, keyboard layouts), shown as a row inside a section.
function SearchList({ items, value, onPick, placeholder, height = 180 }) {
  const t = useTheme();
  const [q, setQ] = useState('');
  // an item is [id, label, extra, words]: words are found but not shown (kbsearchmodel.js)
  const shown = (q.trim() ? items.filter(([id, label, , words]) => rowMatches([id, label, words], q, foldSearch)) : items).slice(0, 300);
  return (
    <View style={{ gap: spacing.s, paddingVertical: spacing.s }}>
      <SearchField value={q} onChange={setQ} placeholder={placeholder} autoFocus />
      <View style={{ height, borderRadius: 8, border: `1px solid ${t.separator}`, backgroundColor: t.mode === 'dark' ? 'rgba(0,0,0,0.12)' : '#ffffff' }}>
        <ScrollView style={{ padding: 4 }}>
          {shown.map(([id, label, extra]) => (
            <View key={id} onClick={() => onPick(id)} style={{ height: 26, flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.s,
              borderRadius: 5, backgroundColor: id === value ? t.accent : 'transparent' }}>
              <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, color: id === value ? '#fff' : t.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{label}</Text>
              {extra ? <Text style={{ fontSize: typeScale.caption, color: id === value ? '#fff' : t.textDim }}>{extra}</Text> : null}
            </View>
          ))}
        </ScrollView>
      </View>
    </View>
  );
}

// ---- appearance ----
// (0.8.9.6.3) a gallery of desktop styles with a page of settings per style: ./Appearance.jsx

// ---- language and region ----

// Progress of the administration helper (generate region, install packages…).
function AdminLog() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const busy = useStore(admin.busy);
  if (!busy) return null;
  return (
    <Section>
      <View style={{ paddingVertical: spacing.m, gap: 3 }}>
        <Text style={{ fontSize: typeScale.callout, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('settings.admin.running', { action: tr(`settings.admin.${busy.action}`), arg: busy.arg })}</Text>
        {busy.log.slice(-6).map((l, i) => <Text key={i} style={{ fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', direction: 'ltr', textAlign: 'start' }}>{statusText(l)}</Text>)}
      </View>
    </Section>
  );
}

const shortLocale = regionOf;    // "en_GB.UTF-8" → "en_GB", "en_IN" stays (sdk/localename.js)

function LanguageRegion() {
  const t = useTheme();
  const { t: tr, lang, region, formatDate, formatTime, formatNumber } = useLocale();
  const [s, set] = useSettings();
  const [msg, setMsg] = useState(null);
  const [showZones, setShowZones] = useState(false);
  const [showRegions, setShowRegions] = useState(false);
  const langs = languages();
  const [locales] = useState(() => lord.locale.available());
  const [zone, setZone] = useState(() => lord.time.zone());
  const [sys, setSys] = useState(() => lord.locale.get().system.LANG || 'C.UTF-8');
  const isAdmin = admin.available();
  // OK replies are status code lines ("tz.set zone=Europe/Madrid"): translated by statusText (TZ-1, QA Round 15 showed
  // the raw line).
  const report = (p, ok) => p.then((m) => { setMsg({ ok: true, text: ok || statusText(m) }); return true; }, (e) => { setMsg({ ok: false, text: e.message }); return false; });

  // Region for formats and for programs (LANG): generated with glibc if needed.
  const regionName = region || langs.find((l) => l.id === lang)?.region || '';
  const generated = (r) => locales.find((l) => regionOf(l.name) === r)?.generated;
  // LANG moves to a region (glibc generates it first if needed); false when it could not be generated
  async function moveLang(r) {
    const name = localeOf(r);
    if (!generated(r)) {
      const ok = await report(admin.run('locale-gen', name), tr('settings.region.generated', { name: r }));
      if (!ok) return false;
      const l = locales.find((x) => regionOf(x.name) === r);
      if (l) l.generated = true;
    }
    lord.locale.set({ LANG: name });
    lord.keyboard?.reloadCompose?.();
    refreshRegion();
    return true;
  }
  // a region the person chose with Change…: the only one saved
  async function useRegion(r) {
    if (await moveLang(r)) set({ region: r });
  }
  // the first preferred language changed: a region the person never chose follows it (langmodel.js followRegion), and
  // following is not saved, so it goes on following (QA 228: adding Italian used to keep it_IT after Spanish came back)
  const primaryChanged = (id) => {
    let env = {};
    try { env = lord.locale.get() || {}; } catch (e) { /* no locale */ }
    const r = followRegion({ explicit: s.region, current: env.user?.LANG, lang: id, langRegion: langs.find((l) => l.id === id)?.region, system: env.system?.LANG });
    if (r) moveLang(r);
  };

  const now = new Date();
  // the language and the country by the code ("Basque · France (eu_FR)", #239), so a search by either finds it (#53),
  // sorted by that label: a language's regions stay together
  const regionItems = [...new Map(locales.map((l) => [shortLocale(l.name), l])).values()]
    .map((l) => { const r = shortLocale(l.name); return [r, regionLabel(r, tOptional), l.generated ? '✓' : '']; })
    .sort((a, b) => compareNames(a[1], b[1]));
  const dim = { fontSize: typeScale.body, color: t.textDim, textAlign: 'end' };
  const langName = langs.find((l) => l.id === lang)?.name || lang;
  return (
    <Stack>
      <PreferredLanguages langs={langs} onPrimary={primaryChanged} />
      <Section title={tr('settings.region.title')} footer={tr('settings.region.hint')}>
        <SettingRow label={regionName ? regionLabel(regionName, tOptional) : '—'}>
          <Button small label={tr('settings.change')} onClick={() => setShowRegions(!showRegions)} />
        </SettingRow>
        {showRegions && <SearchList items={regionItems} value={regionName} placeholder={tr('settings.region.search')}
          onPick={(r) => { setShowRegions(false); useRegion(r); }} />}
        <SettingRow label={tr('settings.region.preview')}>
          <View style={{ alignItems: 'flex-end', gap: 2, paddingVertical: 4 }}>
            <Text style={dim}>{`${formatDate(now, 'long')} · ${formatTime(now)}`}</Text>
            <Text style={dim}>{`${formatDate(now, 'numeric')} · ${formatNumber(1234567.89, 2)}`}</Text>
          </View>
        </SettingRow>
      </Section>
      <Section title={tr('settings.tz.title')}>
        <SettingRow label={zone.split('/').pop().replace(/_/g, ' ')} hint={zone.replace(/_/g, ' ')}>
          <Button small label={tr('settings.change')} onClick={() => setShowZones(!showZones)} />
        </SettingRow>
        {showZones && <SearchList items={lord.time.zones().sort().map((z) => [z, z.replace(/_/g, ' ')])} value={zone} placeholder={tr('settings.tz.search')}
          onPick={(z) => { setShowZones(false); report(admin.run('timezone', z)).then((ok) => { if (ok) { lord.time.reload(); setZone(z); } }); }} />}
      </Section>
      <Section title={tr('settings.system.title')} footer={tr('settings.system.hint', { name: sys })}>
        <ValueRow label="LANG" value={sys} mono>
          <Button small label={tr('settings.system.apply', { name: regionName || '—' })} onClick={() => regionName && report(admin.run('system-locale', localeOf(regionName))).then((ok) => ok && setSys(localeOf(regionName)))} />
        </ValueRow>
      </Section>
      <Section title={tr('settings.pack.title')} footer={tr('settings.pack.hint')}>
        <SettingRow label={langName}>
          <Button small label={tr('settings.pack.install', { lang: langName })}
            onClick={() => report(admin.run('langpack', regionName.startsWith(`${lang.split('-')[0]}_`) ? regionName : lang.split('-')[0]))} />
        </SettingRow>
        <PackImport onDone={(text) => { reloadCatalogs(); setMsg({ ok: true, text }); }} />
      </Section>
      {!isAdmin && <Note tone="warn">{tr('settings.admin.unavailable')}</Note>}
      <AdminLog />
      <Message msg={msg} />
    </Stack>
  );
}

// Preferred languages (docs/LANGUAGES.md): the first one is LordOS's language (its apps too; the
// login screen keeps its own); when a text isn't translated the next ones are used, in order, then English. The header
// says how many languages LordOS is in, counted from the list itself. A row is selected by clicking it and says its
// place (Primary, Second, Third). Under the rows, buttons with their names: Add language… opens the pop-up (the one
// picked becomes the first), Remove takes the selected one out, Use as primary puts it first, ↑ ↓ move it; the bar
// wraps in a narrow window. Without a saved list: the current language, then English, Spanish and Portuguese.
// The card under it is for who doesn't find a language: the whole list (the same pop-up, with the ones already in the
// list too) and the site's page to ask for one. The rules are ./langmodel.js.
function PreferredLanguages({ langs, onPrimary }) {
  const t = useTheme();
  const { t: tr, lang } = useLocale();
  useSettings();
  const list = preferredLanguages().filter((id) => langs.some((l) => l.id === id));
  const [sel, setSel] = useState(lang);
  const [adding, setAdding] = useState(null);     // null, 'add' (the ones not in the list yet) or 'all'
  const escCleared = useRef(false);               // the Escape that only cleared Add language…'s search (AddLanguage)
  const [noBrowser, setNoBrowser] = useState(false);
  const plus = useRef(null);
  const count = shippedCount(langs);
  const save = (next) => {
    if (next === list) return;
    const first = list[0];
    setPreferredLanguages(next);
    if (next[0] !== first) onPrimary(next[0]);
  };
  const remove = () => { const r = removed(list, sel); save(r.list); setSel(r.sel); };
  const add = (id) => { setAdding(null); setSel(id); save(added(list, id)); };
  const place = (i) => { const p = positionOf(i); return p === 'primary' ? tr('settings.lang.primary') : p === 'second' ? tr('settings.lang.second') : p === 'third' ? tr('settings.lang.third') : ''; };
  const group = { flexDirection: 'row', alignItems: 'center', flexWrap: 'wrap', gap: spacing.s };
  return (
    <View style={{ gap: 20 }}>
      <Section title={tr('settings.lang.preferred')} footer={tr('settings.lang.preferredHint')}
        accessory={<Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'end' }}>{tr('settings.lang.count', { count })}</Text>}>
        {list.map((id, i) => {
          const l = langs.find((x) => x.id === id);
          const on = id === sel;
          return (
            <View key={id} onClick={() => setSel(id)} accessibilityRole="row" accessibilityState={{ selected: on }} style={{ minHeight: 40, flexDirection: 'row', alignItems: 'center', gap: spacing.m,
              marginHorizontal: -6, paddingHorizontal: 6, borderRadius: 6, backgroundColor: on ? (t.mode === 'dark' ? 'rgba(10,132,255,0.22)' : 'rgba(10,132,255,0.12)') : 'transparent' }}>
              <Text style={{ width: 130, fontSize: typeScale.body, fontWeight: i === 0 ? 600 : 400, color: t.text, textAlign: 'start' }}>{l.name}</Text>
              <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>
                {`${l.english}${l.user ? ` · ${tr('settings.lang.pack')}` : ''}${l.partial ? ` · ${tr('settings.lang.partial')}` : ''}`}</Text>
              {place(i) ? <Text style={{ fontSize: typeScale.caption, fontWeight: i === 0 ? 600 : 400, color: i === 0 ? t.accent : t.textDim }}>{place(i)}</Text> : null}
            </View>
          );
        })}
        <View style={{ flexDirection: 'row', alignItems: 'center', flexWrap: 'wrap', justifyContent: 'space-between', gap: spacing.s, paddingVertical: 6 }}>
          <View style={group}>
            <View ref={plus}><Button primary final={false} icon="+" label={tr('settings.lang.addButton')} accessibilityLabel={tr('settings.lang.addButton')} onClick={() => setAdding(adding ? null : 'add')} /></View>
            <Button label={tr('settings.lang.removeButton')} disabled={!canRemove(list, sel)} onClick={remove} />
          </View>
          <View style={group}>
            <Button label={tr('settings.lang.makePrimary')} disabled={!canPromote(list, sel)} onClick={() => save(promoted(list, sel))} />
            <Button icon="↑" accessibilityLabel={tr('settings.lang.up')} disabled={!canMove(list, sel, -1)} onClick={() => save(moved(list, sel, -1))} />
            <Button icon="↓" accessibilityLabel={tr('settings.lang.down')} disabled={!canMove(list, sel, 1)} onClick={() => save(moved(list, sel, 1))} />
          </View>
        </View>
        {adding ? (
          <Overlay panel anchor={plus} onClose={() => { if (escCleared.current) { escCleared.current = false; return; } setAdding(null); }}>
            <AddLanguage langs={langs} have={list} all={adding === 'all'} count={count} onAdd={add} onPick={(id) => { setAdding(null); setSel(id); }} escCleared={escCleared} />
          </Overlay>
        ) : null}
      </Section>
      <Section>
        <View style={{ paddingVertical: spacing.m, gap: 4 }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('settings.lang.missing.title')}</Text>
          <Text style={{ fontSize: typeScale.callout, color: t.textDim, lineHeight: 1.4, textAlign: 'start' }}>{tr('settings.lang.missing.text')}</Text>
          <View style={{ flexDirection: 'row', alignItems: 'center', flexWrap: 'wrap', gap: spacing.l }}>
            <TextLink label={tr('settings.lang.missing.all', { count })} onClick={() => setAdding('all')} />
            <TextLink label={tr('settings.lang.missing.ask')} onClick={() => setNoBrowser(!openUrl(LANGUAGE_REQUEST_URL))} />
          </View>
          {noBrowser ? <Note tone="warn" style={{ marginHorizontal: 0 }}>{tr('settings.lang.missing.noBrowser')}</Note> : null}
        </View>
      </Section>
    </View>
  );
}

// A link in a card's text: the accent color, a Tab stop, 28 px high to press.
function TextLink({ label, onClick }) {
  const t = useTheme();
  return (
    <View onClick={onClick} focusable accessibilityRole="link" style={{ minHeight: 28, justifyContent: 'center' }}>
      <Text style={{ fontSize: typeScale.callout, fontWeight: 500, color: t.accent, textAlign: 'start' }}>{label}</Text>
    </View>
  );
}

// The Add language… pop-up: the SDK's language list with its search field (sdk/langpicker.jsx, as on the login screen
// and in the installer): the languages ready to use (bundled or installed packs not in the list yet) and the ones
// LordOS isn't translated into, which can't be added: picking one says so and how to ask for it. all ("See all N
// languages"): the ones already in the list are shown too, marked; picking one of those only selects its row.
// Escape clears the search, then closes (escCleared: the Overlay hears the first Escape too).
function AddLanguage({ langs, have, all, count, onAdd, onPick, escCleared }) {
  const t = useTheme();
  const { t: tr, lang } = useLocale();
  const [missing, setMissing] = useState(null);
  const local = (id) => uiLanguageName(id, tOptional);   // es: «Español (Argentina)», es-ES: «Español (España)»
  const ready = langs.filter((l) => all || !have.includes(l.id)).map((l) => ({ id: l.id, name: l.name, english: l.english, local: local(l.id),
    right: have.includes(l.id) ? tr('settings.lang.inList') : l.user ? tr('settings.lang.pack') : l.partial ? tr('settings.lang.partial') : '' }));
  // zh is listed while neither zh-Hans nor zh-Hant is installed
  const later = LANGUAGE_NAMES.filter(([id]) => !langs.some((l) => l.id === id || l.id.startsWith(`${id}-`)))
    .map(([id, name, en]) => ({ id: `later:${id}`, name, english: en, local: local(id), later: true }));
  const pick = (id, item) => {
    if (item.later) setMissing(item.name);
    else if (have.includes(id)) onPick(id);
    else onAdd(id);
  };
  return (
    <View style={{ position: 'absolute', ...(direction() === 'rtl' ? { right: 0 } : { left: 0 }), top: 34, width: 380, padding: 10, gap: 8, borderRadius: 10, backgroundColor: t.mode === 'dark' ? '#2a2b30' : '#ffffff',
      border: `1px solid ${t.separator}`, boxShadow: '0 16px 40px rgba(0,0,0,0.35)' }}>
      <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{all ? tr('settings.lang.count', { count }) : tr('settings.lang.add')}</Text>
      <LanguagePicker groups={[{ key: 'ready', title: tr('settings.lang.ready'), items: ready }, { key: 'later', title: tr('settings.lang.notYet'), items: later }]}
        uiLang={lang} height={260} rowHeight={28} checkMarks={false} placeholder={tr('settings.lang.search')} emptyText={tr('settings.lang.none')}
        onQuery={(v, how) => { setMissing(null); if (how === 'escape') escCleared.current = true; }} onPick={pick}
        listStyle={{ borderRadius: 8, border: `1px solid ${t.separator}`, backgroundColor: t.mode === 'dark' ? 'rgba(0,0,0,0.15)' : '#fafafb' }} />
      {missing ? <Note>{tr('settings.lang.notYetHint', { name: missing })}</Note> : null}
    </View>
  );
}

// LordOS language pack (built by tools/i18n-pack.mjs): lordos-lang-<id>.json in Downloads. The folders are listed off
// the main thread, once per visit (they were listed on every render of the page, with every file in them).
const PACK_DIRS = ['Descargas', 'Downloads', '.'];
function PackImport({ onDone }) {
  const { t: tr } = useLocale();
  const [found, setFound] = useState([]);
  useEffect(() => {
    let live = true;
    const home = fs.home();
    Promise.all(PACK_DIRS.map((d) => fs.listAsync(d === '.' ? home : `${home}/${d}`).then((list) => list
      .filter((e) => /^lordos-lang-[\w-]+\.json$/.test(e.name)).map((e) => (d === '.' ? e.name : `${d}/${e.name}`)), () => [])))
      .then((lists) => { if (live) setFound(lists.flat()); });
    return () => { live = false; };
  }, []);
  if (!found.length) return null;
  const install = (p) => {
    try {
      const pack = JSON.parse(fs.read(p));
      const id = String(pack.meta?.id || '');
      const files = { meta: JSON.stringify(pack.meta, null, 2) };
      for (const [ns, obj] of Object.entries(pack.catalogs || {})) files[ns] = JSON.stringify(obj, null, 2);
      if (!lord.locale.installPack(id, files)) throw new Error(tr('settings.pack.invalid'));
      onDone(tr('settings.pack.imported', { name: pack.meta.name || id }));
    } catch (e) { onDone(`${p}: ${e.message}`); }
  };
  return (
    <SettingRow label={tr('settings.pack.lordos')} hint={found.join(' · ')}>
      {found.map((p) => <Button small key={p} label={tr('settings.pack.add', { file: p.split('/').pop() })} onClick={() => install(p)} />)}
    </SettingRow>
  );
}

// ---- keyboard ----

// The short label of a layout or input method (US, LA, 한…) in a small key cap.
function KeyCap({ label, active }) {
  const t = useTheme();
  return (
    <View style={{ minWidth: 30, height: 22, paddingHorizontal: 5, borderRadius: 5, alignItems: 'center', justifyContent: 'center',
      backgroundColor: active ? t.accent : t.control }}>
      <Text style={{ fontSize: typeScale.caption, fontWeight: 600, color: active ? '#fff' : t.text }}>{label}</Text>
    </View>
  );
}

// The shortcuts in use with this theme (sdk/shortcuts.js): read only.
function ShortcutsList() {
  const { t: tr } = useLocale();
  const t = useTheme();
  useStore(shortcutsRev);
  return shortcutList().map(({ group, items }) => (
    <Section key={group} title={tr(`settings.kb.shortcuts.${group}`)} footer={group === 'apps' ? tr('settings.kb.shortcuts.note') : undefined}>
      {items.map((it) => (
        <SettingRow key={it.id} label={it.label}>
          <Text style={{ fontSize: typeScale.body, color: t.textDim }}>{it.keys}</Text>
        </SettingRow>
      ))}
    </Section>
  ));
}

function Keyboard() {
  const t = useTheme();
  const { t: tr, lang } = useLocale();
  const [s, set] = useSettings();
  const [sample, setSample] = useState('');
  const [adding, setAdding] = useState(false);
  const [forgetting, setForgetting] = useState(false);
  const all = keyboard.list();
  const mine = keyboard.configured();
  const nameOf = (k) => {
    if (k.ime) return tr(`settings.ime.${k.ime}`);
    const l = all.find((x) => x.id === k.layout);
    const v = l?.variants.find((x) => x.id === k.variant);
    return v ? v.name : l ? l.name : k.layout;
  };
  // each layout, found by its language and country in the interface's language too; worked out only while adding
  const items = useMemo(() => {
    if (!adding) return [];
    let english = {};
    try { english = JSON.parse(lord.locale.catalog('en', 'languages')) || {}; } catch (e) { /* only xkb's names */ }
    const words = layoutWords(english);
    return all.flatMap((l) => [[l.id, l.name, l.id, words(l.id, l.name, tOptional)],
      ...l.variants.map((v) => [`${l.id}(${v.id})`, v.name, `${l.id}(${v.id})`, words(l.id, v.name, tOptional)])]);
  }, [adding, all, lang]);
  const add = (id) => {
    const m = /^([\w-]+)(?:\(([\w-]+)\))?$/.exec(id);
    if (!m) return;
    const k = { layout: m[1], variant: m[2] || '' };
    if (!mine.some((x) => x.layout === k.layout && x.variant === k.variant && !x.ime)) keyboard.set([...mine, k].slice(0, 6));
    setAdding(false);
  };
  // Input method: it goes on top of the Latin keyboard (us) and is chosen like any layout.
  const addIme = (id) => { if (!mine.some((x) => x.ime === id)) keyboard.set([...mine, { layout: 'us', variant: '', ime: id }].slice(0, 6)); };
  const active = s.keyboardIndex || 0;
  // the keys that switch layouts and methods, named in words from sdk/shortcuts.js (#348); with two or more the
  // layouts' footer says them too, not only the input methods'
  const [keyA, keyB] = shortcutWords('nextKeyboard');
  const switchKeys = { a: keyA, b: keyB };
  const dict = keyboard.active()?.ime ? keyboard.dictionaryProblem() : null;
  const dictText = { big: 'settings.ime.dictBig', bad: 'settings.ime.dictBad', order: 'settings.ime.dictOrder' };
  return (
    <Stack>
      <Section title={tr('settings.kb.layouts')} footer={mine.length > 1 ? tr('settings.kb.hintSeveral', switchKeys) : tr('settings.kb.hint')}>
        {mine.map((k, i) => (
          <SettingRow key={`${k.layout}${k.variant}${k.ime || ''}`} icon={<KeyCap label={keyboard.label(k)} active={i === active} />} label={nameOf(k)}>
            {i !== active && <Button small label={tr('settings.kb.use')} onClick={() => set({ keyboardIndex: i })} />}
            {mine.length > 1 && <Button small label="−" onClick={() => keyboard.set(mine.filter((_, j) => j !== i))} />}
          </SettingRow>
        ))}
        {adding && all.length > 0 ? <SearchList items={items} placeholder={tr('settings.kb.search')} onPick={add} height={220} /> : null}
        <Actions style={{ paddingVertical: spacing.s }}>
          <Button small label={tr('settings.kb.add')} onClick={() => setAdding(!adding)} />
        </Actions>
      </Section>
      {!all.length && <Note tone="warn">{tr('settings.kb.noxkb')}</Note>}
      <Section title={tr('settings.ime.title')} footer={tr('settings.ime.hint', switchKeys)}>
        {keyboard.engines.map((e) => (
          <SettingRow key={e.id} icon={<KeyCap label={e.label} />} label={tr(`settings.ime.${e.id}`)}>
            {!mine.some((x) => x.ime === e.id) && <Button small label={tr('settings.ime.add')} onClick={() => addIme(e.id)} />}
          </SettingRow>
        ))}
      </Section>
      {mine.some((x) => x.ime === 'kana') && (
        <Section title={tr('settings.ime.kana')} footer={tr('settings.ime.learnHint')}>
          <SettingRow label={tr('settings.ime.learn')}>
            <Toggle small on={s.imeWords !== false} onChange={(v) => set({ imeWords: v })} />
          </SettingRow>
          <SettingRow label={tr('settings.ime.learned')}>
            <Text style={{ fontSize: typeScale.body, color: t.textDim }}>{formatNumber(ime.words())}</Text>
            <Button small label={tr('settings.ime.forget')} disabled={!ime.words()} onClick={() => setForgetting(true)} />
          </SettingRow>
        </Section>
      )}
      {forgetting ? (
        <WindowSheet>{(area) => (
          <ConfirmDialog area={area} destructive title={tr('settings.ime.forget')} detail={tr('settings.ime.forgetAsk')} okLabel={tr('settings.ime.forget')}
            onOk={() => { ime.forgetWords(); setForgetting(false); }} onCancel={() => setForgetting(false)} />
        )}</WindowSheet>
      ) : null}
      {keyboard.active()?.ime && keyboard.missingDictionary() && <Note tone="warn">{tr('settings.ime.noDict')}</Note>}
      {dict && <Note tone="warn">{tr(dictText[dict.problem], { file: dict.file })}</Note>}
      <Section title={tr('settings.osk.title')} footer={tr('settings.osk.hint')}>
        <Actions style={{ paddingVertical: spacing.s }}>
          <Button small label={tr('settings.osk.show')} onClick={() => osk.show()} />
        </Actions>
      </Section>
      <Section title={tr('settings.kb.test')} footer={tr('settings.kb.testHint')}>
        <View style={{ paddingVertical: spacing.s }}>
          <TextInput value={sample} onChange={setSample} placeholder={tr('settings.kb.placeholder')} onCancel={() => setSample('')} />
        </View>
      </Section>
      <SpellingSettings />
      <SwitcherSettings tr={tr} />
      <ShortcutsList />
      <AppShortcutsSettings tr={tr} />
      <GlobalShortcutsSettings tr={tr} />
    </Stack>
  );
}

// What starts at login (#500): the Dock's Open at Login apps (each removable here), the machines that start with the
// session, and how long this session's desktop took to come (lord.stats().startup, from lord-server).
const secs = (ms) => (ms / 1000).toFixed(1);
function AtLogin() {
  const { t: tr } = useLocale();
  const [s] = useSettings();
  const apps = useLauncherApps();
  const items = loginAppItems(s.loginApps, apps);
  const machines = Array.isArray(s.machinesAtLogin) ? s.machinesAtLogin.length : 0;
  let st = null;
  try { st = lord.stats().startup || null; } catch (e) { /* no stats */ }
  const nameOf = (it) => (it.app ? (it.app.kind === 'linux' ? shortAppName(it.app) : it.app.name) : tr('settings.session.atLogin.missing', { name: it.key }));
  return (
    <>
      <Section title={tr('settings.session.atLogin')} footer={tr('settings.session.atLogin.hint')}>
        {items.length ? items.map((it) => (
          <SettingRow key={it.id} label={nameOf(it)}>
            <Button small label={tr('settings.session.atLogin.remove')} onClick={() => settings.set({ loginApps: withoutLoginApp(settings.get().loginApps, it.id) })} />
          </SettingRow>
        )) : <SettingRow label={tr('settings.session.atLogin.none')} />}
        {machines ? (
          <SettingRow label={tr('settings.session.atLogin.machines', { count: machines })}>
            <Button small label={tr('machines.title')} onClick={() => wm.open('machines')} />
          </SettingRow>
        ) : null}
      </Section>
      {st && st.shownMs != null ? (
        <Section footer={st.themeLoadMs != null ? tr('settings.session.startup.hint', { load: secs(st.themeLoadMs), compile: secs(st.themeCompileMs || 0) }) : null}>
          <ValueRow label={tr('settings.session.startup')} value={tr('settings.session.startup.value', { s: secs(st.shownMs) })} />
        </Section>
      ) : null}
    </>
  );
}

function Session() {
  const { t: tr } = useLocale();
  useSettings();
  const mode = restoreMode();
  return (
    <Stack>
      <AtLogin />
      <Section footer={tr('settings.session.restoreHint')}>
        <SettingRow label={tr('settings.session.restore')}>
          <PopUp value={mode} onChange={setRestoreMode} options={['always', 'ask', 'off'].map((m) => [m, tr(`settings.session.restore.${m}`)])} />
        </SettingRow>
        <SettingRow label={tr('settings.session.browsers')} hint={tr('settings.session.browsersHint')} disabled={mode === 'off'}>
          <Toggle small on={restoreBrowsers()} onChange={(v) => { if (mode !== 'off') setRestoreBrowsers(v); }} />
        </SettingRow>
      </Section>
      <Section footer={tr(session.managed() ? 'settings.session.hintManaged' : 'settings.session.hint')}>
        <SettingRow label={tr('shell.menu.logout')}>
          <Button small label={tr('shell.menu.logout')} onClick={() => session.quit()} />
        </SettingRow>
      </Section>
    </Stack>
  );
}

// ---- window ----

// A padlock drawn with views (🔒 is a color emoji on the system fonts).
function LockGlyph() {
  return (
    <View style={{ width: 12, height: 13, alignItems: 'center' }}>
      <View style={{ width: 8, height: 9, borderRadius: 4, border: '2px solid #fff' }} />
      <View style={{ position: 'absolute', top: 5, width: 12, height: 8, borderRadius: 2, backgroundColor: '#fff' }} />
    </View>
  );
}

// A lightning bolt: two offset bars joined by a short one (⚡ is a color emoji).
function BoltGlyph() {
  return (
    <View style={{ width: 12, height: 14, direction: 'ltr' }}>
      <View style={{ position: 'absolute', left: 5, top: 0, width: 4, height: 7, borderRadius: 1, backgroundColor: '#fff' }} />
      <View style={{ position: 'absolute', left: 2, top: 5, width: 8, height: 3, borderRadius: 1, backgroundColor: '#fff' }} />
      <View style={{ position: 'absolute', left: 3, top: 7, width: 4, height: 7, borderRadius: 1, backgroundColor: '#fff' }} />
    </View>
  );
}

// A fan: three rounded blades around a hub.
function FanGlyph() {
  return (
    <View style={{ width: 14, height: 14, direction: 'ltr' }}>
      {[0, 120, 240].map((r) => (
        <View key={r} style={{ position: 'absolute', left: 0, top: 0, width: 14, height: 14, transform: `rotate(${r}deg)` }}>
          <View style={{ position: 'absolute', left: 6, top: 0, width: 5, height: 7, borderTopRightRadius: 5, borderTopLeftRadius: 2, borderBottomRightRadius: 2, backgroundColor: '#fff' }} />
        </View>
      ))}
      <View style={{ position: 'absolute', left: 5, top: 5, width: 4, height: 4, borderRadius: 2, backgroundColor: '#fff' }} />
    </View>
  );
}

// A chip: a square body with three pins on each side.
function ChipGlyph() {
  return (
    <View style={{ width: 14, height: 14, direction: 'ltr' }}>
      <View style={{ position: 'absolute', left: 3, top: 3, width: 8, height: 8, borderRadius: 1.5, backgroundColor: '#fff' }} />
      {[4, 6.5, 9].map((y) => (
        <View key={y}>
          <View style={{ position: 'absolute', left: 0, top: y - 0.5, width: 3, height: 1.5, backgroundColor: '#fff' }} />
          <View style={{ position: 'absolute', left: 11, top: y - 0.5, width: 3, height: 1.5, backgroundColor: '#fff' }} />
        </View>
      ))}
    </View>
  );
}

// A graphics card: a board with a fan and its connector's pins below.
function GpuGlyph() {
  return (
    <View style={{ width: 14, height: 14, direction: 'ltr' }}>
      <View style={{ position: 'absolute', left: 0, top: 3, width: 14, height: 7, borderRadius: 1.5, backgroundColor: '#fff' }} />
      <View style={{ position: 'absolute', left: 6.5, top: 4.5, width: 4, height: 4, borderRadius: 2, backgroundColor: '#5e5ce6' }} />
      <View style={{ position: 'absolute', left: 2, top: 10, width: 7, height: 2, backgroundColor: '#fff' }} />
    </View>
  );
}

// Sidebar groups (as in TangoOS), each with a name (skinmodel.js SETTINGS_GROUPS): [id, component, icon color, symbol (a
// glyph or a component)]. The column draws the one-colour icon menumodel.js SECTION_ICON names; the color and the symbol
// are what a theme's skin gets (skinmodel.js SectionIcon). A new section: its entry here and its icon there.
const GROUPS = [
  [['general', General, '#8e8e93', 'i'], ['appearance', Appearance, '#3a3a3c', '◐'], ['wallpaper', WallpaperGallery, '#30b0c7', '▣'], ['dock', DockSettings, '#3a3a3c', '▁'], ['displays', DisplaysSettings, '#0a84ff', '▭']],
  [['network', NetworkSettings, '#0a84ff', '⇅'], ['bluetooth', BluetoothSettings, '#0a84ff', 'ᛒ'], ['sound', SoundSettings, '#ff375f', '♪'], ['notifications', NotificationsSettings, '#ff3b30', '◉'], ['printers', PrintersSettings, '#636366', '⎙'], ['clipboard', ClipboardSettings, '#5e5ce6', '⎘'], ['sharing', SharingSettings, '#34c759', '⇄'], ['cloud', CloudSettings, '#0a84ff', '☁']],
  [['language', LanguageRegion, '#30b0c7', 'A'], ['datetime', DateTimeSettings, '#0a84ff', '◷'], ['keyboard', Keyboard, '#8e8e93', '⌨'], ['trackpad', TrackpadSettings, '#8e8e93', '▭'], ['defaultapps', DefaultAppsSettings, '#8e8e93', '◫'], ['webapps', WebAppsSettings, '#5e5ce6', '◎'], ['flatpak', FlatpakSettings, '#4a86cf', '◇'], ['android', AndroidSettings, '#3ddc84', 'A'], ['ai', AISettings, '#bf5af2', '✦']],
  [['battery', BatterySettings, '#30d158', '▮'], ['power', PowerSettings, '#30d158', BoltGlyph], ['cooling', CoolingSettings, '#32ade6', FanGlyph], ['firmware', FirmwareSettings, '#5e5ce6', ChipGlyph], ['gpus', GpusSettings, '#5e5ce6', GpuGlyph], ['privacy', PrivacySettings, '#0a84ff', LockGlyph], ['users', UsersSettings, '#0a84ff', '☺'], ['updates', Updates, '#8e8e93', '↻'], ['session', Session, '#ff453a', '↪']],
];
const SECTIONS = GROUPS.flat();
// Pages whose every answer is the person's own (docs/HANDS.md "Never"; the list is sdk/handsdeny.js): an AI agent never
// reads, clicks or types in them (handsDeny).
// Board firmware
// only on a BCM2712 board (Raspberry Pi 5, 500, CM5: lord.system.info().board)
const isPi5 = () => { try { return lord.system.info().board === 'pi5'; } catch (e) { return false; } };
// Battery: on a computer with one, or when something connected has a battery (docs/BATTERY.md)
const hasAnyBattery = () => { try { return !!battery.get()?.hasBattery || deviceList().length > 0; } catch (e) { return false; } };
// Graphics cards: with any GPU (lord.vm.gpus; docs/MACHINES-GPU.md): the compatibility report and NVIDIA's status are for every computer
const sectionShown = (id, hasPad, pi5 = isPi5(), gpus = id === 'gpus' && anyGpus()) => (id !== 'firmware' || pi5) && (id !== 'battery' || hasAnyBattery())
  && (id !== 'gpus' || gpus);

// The Dock's right-click menu lists every section, in the sidebar's order and with its names; one
// opens Settings on that page (sdk/dock.js, quick actions). Built from SECTIONS, so it never drifts.
registerDockActions('settings', () => SECTIONS.filter(([id]) => sectionShown(id, hasTouchpad()))
  .map(([id]) => ({ id, label: `settings.section.${id}`, args: { section: id } })));

function SectionIcon({ color, glyph: G, size = 20 }) {
  return typeof G === 'string'
    ? <Badge glyph={G} color={color} size={size} />
    : <Badge color={color} size={size}><G /></Badge>;
}

// the session's own account (its picture and color), or null (no lord.users: an older server, a test)
function selfUser() {
  try { return (typeof lord.users === 'undefined' ? null : (lord.users.list().users || []).find((u) => u.self)) || null; } catch (e) { return null; }
}

// Session user: the account's picture (or its initials on its color, as Users draws it), name and whether they are an
// administrator. Read again when the Users page is opened or left (where the picture is changed).
function UserCard({ onClick, selected }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [hover, setHover] = useState(false);
  const info = useSystemInfo(60000);
  const name = info.fullName || info.user || '';
  const [me, setMe] = useState(selfUser);
  useEffect(() => { setMe(selfUser()); }, [selected, name]);
  const user = me || { name: info.user || '?', full: name };
  return (
    <View onClick={onClick} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingHorizontal: 8, paddingVertical: 6, borderRadius: 8,
        backgroundColor: selected || hover ? t.hover : 'transparent' }}>
      <UserAvatar user={user} size={36} />
      <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
        <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{name}</Text>
        <Text style={{ fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>
          {info.admin ? tr('settings.user.admin') : tr('settings.user.standard')}</Text>
      </View>
    </View>
  );
}

// The open section survives the interface being remounted when the language changes.
let lastSection = 'general';
// the request (wm.open's args.nonce) already followed: a remount after a language change finds the same args, and
// following them again opened the section the window was first opened on (QA 228: Appearance instead of Language)
let lastNonce = null;
// the theme's page of categories (home skin) shown or left in which window, kept across that remount too (a window
// opened again starts as before)
let lastHome = { win: null, at: true };
// a small window (a Workspaces tile): below SIDE_AT (pagewidth.js) the sections hide behind a button in the title bar

// Other apps open a section: wm.open('settings', { args: { section: 'network', page: 'vpn' } }).
export default function Settings() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const { args, id: winId } = useAppWindow();
  const [section, setSectionState] = useState(lastSection);
  const [query, setQuery] = useState('');
  const side = useSidebar(SIDE_AT);
  // (0.8.9.6.2) a theme's `home` skin (docs/THEMES-GUIDE.md, "App skins → Settings"): a page of categories before a
  // section is open; Settings opens on it unless another app asked for a section
  const homeSkin = useSkin('settings', 'home');
  const [atHomeState, setAtHomeState] = useState(() => (winId != null && lastHome.win === winId ? lastHome.at : !args?.section));
  const setAtHome = (v) => { lastHome = { win: winId, at: v }; setAtHomeState(v); };
  const atHome = !!homeSkin && atHomeState;
  // a person-only page: out of an AI agent's reach (sdk/handsdeny.js); 'person' when the person may lend it to one agent
  const denied = settingsPageDeny(section);
  const setSection = (s) => { lastSection = s; setSectionState(s); setAtHome(false); subPage.set(null); if (side.narrow) side.close(); };
  // the mouse's back and forward buttons (#234) walk sections and a section's sub-pages (subpage.js: Wallpaper's collections)
  const sub = useStore(subPage);
  // (docs/SETTINGS-MENUS.md) a section with pages of its own has a menu: a second column beside this window's own one, or
  // in a narrow window the section's first page. subPage names its row, the only memory there is of it.
  const menu = useSectionMenu(section);
  const menuColumn = useSettingsMenuColumn() && !side.narrow;
  const row = menu ? menu.shown(sub) : null;
  const menuFirst = !!menu && !menuColumn && !sub;       // narrow, no row chosen: the menu is the page
  const rowNever = !!menu && !menuFirst && menu.never(row);
  const menuKeys = useRef(null);
  const setRow = (id) => { subPage.set(id); };
  useEffect(() => { if (menu && !menuFirst && !rowNever) menuLast.set((m) => ({ ...m, [section]: row })); }, [section, row, menuFirst]);
  useVisitHistory(placeOf(section, menu ? visitOf(section, menuColumn, row, sub) : sub), (p) => { const [s, sp] = splitPlace(p); if (agentPicksNever(s)) return; lastSection = s; setSectionState(s); subPage.set(sp); });
  // Escape in a page of the menu: back to the menu (the keyboard to the page's row; in a narrow window, the menu itself).
  // A sheet or a pop-up that is open takes its own Escape first.
  useKeyboard((ev) => {
    if (ev.key !== 'Escape' || !menu || menuFirst || atHome || windowSheetCount(winId) > 0 || popupOpen() || popUpShown()) return;
    if (menuColumn) menuKeys.current?.focus(); else subPage.set(null);
  });
  // 'themes' (the old Themes page, links from older help) now opens Appearance
  // (0.8.9.6.2) a page is a row of the section's menu: { section: 'ai', page: 'sentinela' }, { section: 'privacy', page:
  // 'camera' } (menumodel.js linkPlace; set after setSection clears it). One the section doesn't have opens the section.
  useEffect(() => {
    const sec = args?.section === 'themes' ? 'appearance' : args?.section;
    if (!sec || !SECTIONS.some(([id]) => id === sec) || args.nonce === lastNonce) return;
    lastNonce = args.nonce;
    setSection(sec);
    // Hands' pages are places of their own: 'hands/alma' opens Alma's, a bare 'hands' the one handsnav.js picks (General →
    // Settings while Hands is paused)
    const place = linkPlace(sec, args?.page);
    if (place) subPage.set(sec === 'ai' ? handsPlaceFor(place) : place);
  }, [args?.nonce]);
  // the Hands page chosen last is remembered while this window is open: closed, it is forgotten, and a Hands page left
  // open is not where Settings comes back (the next visit opens the page that fits then: paused, an agent connected)
  useEffect(() => () => { handsLast.set(null); menuLast.set({}); if (isHandsPlace(subPage.get())) subPage.set(null); }, []);
  const [, Body] = SECTIONS.find(([id]) => id === section) || SECTIONS[0];
  const q = foldSearch(query.trim());
  // a section picked from a search opens the row of its menu that has the words ("camera", "audit": searchmodel.js
  // searchPlace); without a search, or when the words are the section's own, it opens as always
  // (Hands) a page no level opens (Privacy, Sharing) is not picked for an agent's input (its sidebar row, search and
  // Enter): the call says person-only, as the shell's launch gate does for a link to it
  const agentPicksNever = (id) => {
    if (!settingsPageNever(id)) return false;
    let agent = false;
    try { agent = typeof lord !== 'undefined' && !!lord.hands?.injecting?.(); } catch (e) { agent = true; }
    if (agent) { try { lord.hands?.refuseInput?.('person-only'); } catch (e) { /* not picked anyway */ } }
    return agent;
  };
  const pick = (id) => { if (agentPicksNever(id)) return; const place = searchPlace(id, query, tr); setSection(id); if (place) subPage.set(id === 'ai' ? handsPlaceFor(place) : place); };
  // Mouse & Trackpad always shows (its touchpad rows need a touchpad, which lord-sessiond lends with the monitor);
  // hasPad is still passed to sectionShown, which only hides Board firmware off a Raspberry Pi 5
  const hasPad = useTrackpads().some((d) => d.kind === 'touchpad');
  const [pi5] = useState(isPi5);
  const [gpus] = useState(anyGpus);
  const visible = (id) => sectionShown(id, hasPad, pi5, gpus) && foldSearch(sectionWords(id, tr)).includes(q);
  const groupIndex = GROUPS.map((g, i) => (g.some(([id]) => visible(id)) ? i : -1)).filter((i) => i >= 0);
  const groups = GROUPS.map((g) => g.filter(([id]) => visible(id))).filter((g) => g.length);
  // told to Hands' events bus (handseventsmodel.js; docs/HANDS.md "App events"): the page shown, never a person-only one
  // (those have no word, here or in lord-server's table), and how many pages a search left (after a pause, never its text)
  useEffect(() => { const e = atHome ? null : pageEvent(section, !!denied); if (e) handsEvent('settings', e.kind, e.detail); }, [section, atHome]);
  const found = groups.reduce((n, g) => n + g.length, 0);
  useEffect(() => {
    const e = searchEvent(q, found);
    if (!e) return undefined;
    const id = setTimeout(() => handsEvent('settings', e.kind, e.detail), 300);
    return () => clearTimeout(id);
  }, [q, found]);
  const pad = side.narrow ? spacing.l : spacing.xxl;
  // the view model a theme's skin gets: the sections and Settings' own ways to move between them
  const skinned = useSkinned('settings');
  const info = useSystemInfo(60000);
  const vm = skinned ? settingsViewModel({ atHome, section, query, groups, groupIndex, tr, SectionIcon, userName: info.fullName || info.user, admin: info.admin }, {
    open: (id) => { if (SECTIONS.some(([x]) => x === id) && sectionShown(id, hasPad, pi5, gpus) && !agentPicksNever(id)) setSection(id); },
    home: () => { if (homeSkin) { setAtHome(true); subPage.set(null); } },
    search: (q) => setQuery(String(q || '')),
    users: () => setSection('users'),
  }) : null;
  const sidebar = (
      <View style={{ width: SIDE_W, flex: side.narrow ? 1 : undefined, backgroundColor: t.sidebarBg, paddingTop: spacing.m }}>
        <Hairline edge="end" />
        <View style={{ paddingHorizontal: 10, gap: spacing.s }}>
          <SearchField value={query} onChange={setQuery} placeholder={tr('settings.search')}
            onSubmit={() => groups[0] && pick(groups[0][0][0])} />
          <UserCard onClick={() => setSection('users')} selected={section === 'users'} />
        </View>
        <ScrollView focusable={false} style={{ flex: 1, marginTop: spacing.xs }}>
          <View style={{ paddingHorizontal: 10, paddingBottom: spacing.m }}>
            <SettingsMenuRows page={section} onPick={pick} groups={groups.map((g, i) => ({ id: SETTINGS_GROUPS[groupIndex[i]], title: tr(`settings.skin.group.${SETTINGS_GROUPS[groupIndex[i]]}`),
              rows: g.map(([id]) => ({ id, icon: sectionIcon(id), label: tr(`settings.section.${id}`) })) }))} />
            {!groups.length && <Text style={{ fontSize: typeScale.callout, color: t.textDim, margin: spacing.s, textAlign: 'start' }}>{tr('settings.noResults')}</Text>}
          </View>
        </ScrollView>
      </View>
  );
  return (
    <View style={{ flex: 1, flexDirection: 'row' }}>
      {side.narrow ? null : <SkinRegion app="settings" region="sidebar" model={vm}>{sidebar}</SkinRegion>}
      {/* the section's own menu: person-only as the section is, and Hands' rows never an agent's (sdk/settingsmenu.jsx) */}
      {menu && menuColumn && !atHome ? <SettingsMenu key={section} groups={menu.groups} page={row} onPick={setRow} menuRef={menuKeys} handsDeny={denied} handsSurface={denied ? `settings:${section}` : undefined} /> : null}
      {atHome ? <View style={{ flex: 1, minWidth: 0 }}><SkinRegion app="settings" region="home" model={vm} /></View> : (
      // a person-only page (sdk/handsdeny.js): the whole content column is handsDeny, its header (Cloud's Add Account)
      // included, and so are its sheets below (security scan 0.8.9.6.2, F4)
      // (2026-12-13) DenyView: what the page draws out of place (a sheet, a confirmation, a list, a menu) inherits it
      <DenyView handsDeny={denied} handsSurface={denied ? `settings:${section}` : undefined} style={{ flex: 1, minWidth: 0 }}>
        <View style={{ height: 48, flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: pad }}>
          <Hairline edge="bottom" />
          {side.narrow ? <SidebarToggle small shown={side.shown} onClick={side.toggle} /> : null}
          {menu && !menuColumn && !menuFirst ? <SettingsMenuBack never={rowNever} label={tr('settings.menu.back')} onClick={() => subPage.set(null)} /> : null}
          <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.title, fontWeight: 600, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>
            {menu && !menuFirst && row !== sectionHome(section) ? `${tr(`settings.section.${section}`)} · ${menu.label(row)}` : tr(`settings.section.${section}`)}</Text>
          {section === 'cloud' && (menuFirst || row === 'overview') ? <CloudHeaderAction /> : null}
        </View>
        <ScrollView resetKey={placeOf(section, menuFirst ? null : row || sub)} style={{ flex: 1 }}>
          <View style={{ paddingHorizontal: pad, paddingTop: side.narrow ? spacing.l : spacing.xl, alignItems: 'center' }}>
            {/* Cloud's account page has two columns, Wallpaper, AI and (0.8.9.6.3) Appearance are galleries: they take a wider column on wide windows */}
            <DenyView handsDeny={denied} handsSurface={denied ? `settings:${section}` : undefined} style={{ width: '100%', maxWidth: section === 'cloud' ? 980 : section === 'wallpaper' || section === 'ai' || section === 'appearance' ? 1180 : 680 }}>
              {menuFirst ? (
                <View style={{ gap: spacing.l }}>
                  {section === 'privacy' ? <Note>{tr('privacy.intro')}</Note> : null}
                  <SettingsMenuPage key={section} groups={menu.groups} page={null} onPick={setRow} menuRef={menuKeys} />
                </View>
              ) : <Body row={menu ? row : undefined} page={section === 'cloud' || section === 'ai' ? args?.page : undefined}
                sheet={section === 'cloud' ? args?.sheet : undefined} nonce={section === 'cloud' ? args?.nonce : undefined}
                alert={section === 'ai' ? args?.alert : undefined} />}
            </DenyView>
          </View>
        </ScrollView>
        {/* Appearance: the picked style and its Apply stay in view under the page, however far down it is scrolled */}
        {section === 'appearance' ? <AppearanceBar /> : null}
      </DenyView>)}
      {side.narrow && side.shown ? <SidebarOverlay width={SIDE_W} onClose={side.close}>{sidebar}</SidebarOverlay> : null}
      {/* Cloud's sheets: inside this window, over its content, never in the shell's modal layer (docs/CLOUD.md 18.2) */}
      {section === 'cloud' ? <CloudSheets handsDeny={denied} /> : null}
    </View>
  );
}
