// Settings → Privacy — per-app permissions («Privacy & Security»), one row of the menu per thing an app can reach
// (menumodel.js; docs/SETTINGS-MENUS.md): the apps that asked for it or have it, and the choice for each. The Monitor adds
// its own sections through registerPrivacySection (sdk/privacy.js); this page does not know about the Monitor.
import { View, t, useLocale, useTheme, Segmented, useStore, perms, permsRev, privacySections, useIndicators, share, shareRev, packages, appName, getApp, listApps, shortcutsWho, shortcutsWhoText, castAppName, castAppIcon } from '@lordos/sdk';
import { Stack, Section, SettingRow, Note, StatusDot, tint } from './ui.jsx';
import { HistorySection } from './History.jsx';
import { privacyApps, rowChoices, isLinuxScreen, privacyRow, privacySlots } from './privacymodel.js';
import { ScreenRow } from './ScreenRow.jsx';

// A Linux app's "shortcuts" name: the installed app's whose .desktop entry runs the program (or Flatpak app)
// lord-server checked it is (lord.wayland.shortcutsName reads the entries once per key), else the identity's short
// form ("flatpak:<id>", "program:<path>", server/src/wl/kbinhibit.h)
const linuxNames = new Map();
function linuxName(id, who) {
  if (!linuxNames.has(id)) {
    let n = '';
    try { n = (typeof lord !== 'undefined' && lord.wayland?.shortcutsName?.(id)) || ''; } catch (e) { /* no compositor */ }
    linuxNames.set(id, n);
  }
  return linuxNames.get(id) || who.short;
}

// Permissions lord-server keeps by the identity it checked (server/src/wl/kbinhibit.h), never declared by a manifest
const BY_IDENTITY = new Set(['shortcuts', 'idle', 'vr']);

// A decision's app as the person knows it: a LordOS app's name, or a Linux app's for "shortcuts", "idle" and "vr"
function nameOf(id, perm) {
  if (isLinuxScreen(id, perm)) return castAppName({ who: id });
  const who = BY_IDENTITY.has(perm) ? shortcutsWho(id) : null;
  if (who && who.kind !== 'lord') return linuxName(id, who);
  // the camera for Android apps (sdk/androidcam.js): the same switch as Settings → Android's
  if (id === 'android') return t('android.settings.title');
  return appName(getApp(id)) || id;
}

// A decision this page lists: for "shortcuts", only those whose app lord-server can tell (the first format's
// "desktop:<app_id>" and "exe:<path>" were never released and are ignored)
const listed = (d) => !BY_IDENTITY.has(d.perm) || !!shortcutsWho(d.app);

// Apps that declared a permission (a package's or a built-in app's manifest) or already have a saved decision
// (privacymodel.js; a built-in app is listed before it ever asked, GitHub #219).
const appsFor = (perm, decisions) => privacyApps(perm, { packages: packages.list(), systemApps: listApps(), decisions, listed, nameOf });

const shareList = (perm) => share.grants().filter((g) => g.perm === perm);

// How many apps a row lists, for the menu.
export function privacyCount(id) {
  const r = privacyRow(id);
  if (!r) return 0;
  const decisions = r.perms.length ? perms.list() : [];
  return new Set([...r.perms.flatMap((p) => appsFor(p, decisions).map(([app]) => app)), ...(r.share ? shareList(r.share).map((g) => g.id) : [])]).size;
}

// One app of a permission's list: its icon, its name, what kind of program it is or where it is (hint) and its choice
// at the end; where the page is too narrow for both, the choice goes under the name (SettingRow wrap).
function PermRow({ app, name, hint, children }) {
  const th = useTheme();
  const Icon = app ? getApp(app)?.Icon || castAppIcon(app) : null;
  return (
    <SettingRow wrap label={name} hint={hint} icon={Icon ? <Icon size={24} /> : <View style={{ width: 24, height: 24, borderRadius: 6, backgroundColor: th.control }} />}>
      {children}
    </SettingRow>
  );
}

// title: only where the row of the menu has more than one list (Network and incoming connections)
function PermSection({ perm, title }) {
  const { t: tr } = useLocale();
  useStore(permsRev);
  const apps = appsFor(perm, perms.list());
  if (!apps.length) return null;
  return (
    <Section title={title ? tr(`privacy.perm.${perm}`) : undefined} footer={title ? tr(`privacy.permHint.${perm}`) : undefined}>
      {apps.map(([id, name]) => (isLinuxScreen(id, perm) ? <ScreenRow key={id} id={id} name={name} Row={PermRow} /> :
        <PermRow key={id} app={id} name={name} hint={BY_IDENTITY.has(perm) ? shortcutsWhoText(id) || undefined : undefined}>
          <Segmented small final value={perms.get(id, perm)} onChange={(s) => perms.set(id, perm, s)}
            options={rowChoices(id, perm, perms.builtinDefault(id, perm)).map(([k, label]) => [k, tr(label)])} />
        </PermRow>
      ))}
    </Section>
  );
}

// What is using the camera or the microphone right now, on its own row's page.
function InUse({ row }) {
  const { t: tr } = useLocale();
  const list = useIndicators().filter((d) => d.kind === row);
  if (!list.length) return null;
  return (
    <Section>
      {list.map((d) => (
        <SettingRow key={d.kind} icon={<StatusDot color={tint.warn} />} label={`${tr(`privacy.inUse.${d.kind}`)}: ${d.apps.join(', ')}`} />
      ))}
    </Section>
  );
}

// The screen-sharing API's two permissions: decisions in a root-owned file (sdk/share.js), so they aren't in perms.
function ShareSection({ perm, title }) {
  const { t: tr } = useLocale();
  useStore(shareRev);
  const list = shareList(perm);
  if (!list.length) return null;
  return (
    <Section title={title ? tr(`privacy.perm.${perm}`) : undefined} footer={title ? tr(`privacy.permHint.${perm}`) : undefined}>
      {list.map((g) => {
        const app = g.id.replace(/^(desktop|lpk|flatpak):/, '');
        return (
          <PermRow key={g.id} app={g.id.startsWith('lpk:') ? app : null} name={app} hint={g.exe}>
            <Segmented small final value={g.state} onChange={(v) => share.set(g.id, perm, v, g.exe)}
              options={[['allow', tr('privacy.allowShort')], ['ask', tr('privacy.askShort')], ['deny', tr('privacy.denyShort')]]} />
          </PermRow>
        );
      })}
    </Section>
  );
}

// row: the menu's (menus.jsx). First what it is about, in a line; then its apps, or that there are none; then what other
// parts registered for it.
export function PrivacySettings({ row }) {
  const { t: tr } = useLocale();
  useStore(permsRev);
  useStore(shareRev);
  const slots = privacySlots(useStore(privacySections), row);
  if (row === 'history') return <Stack><HistorySection /></Stack>;
  const r = privacyRow(row) || { perms: [] };
  const own = r.perms.length || r.share;
  const main = r.perms[0] || r.share;
  return (
    <Stack>
      {own ? <Note>{tr(`privacy.permHint.${main}`)}</Note> : null}
      <InUse row={row} />
      {own && !privacyCount(row) ? <Note>{tr('settings.menu.none')}</Note> : null}
      {r.perms.map((perm) => <PermSection key={perm} perm={perm} title={perm !== main} />)}
      {r.share ? <ShareSection perm={r.share} title={r.share !== main} /> : null}
      {slots.map((s) => <s.Component key={s.id} />)}
      {own ? <Note>{tr('privacy.intro')}</Note> : null}
    </Stack>
  );
}
