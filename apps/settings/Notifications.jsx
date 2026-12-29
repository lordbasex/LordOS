// Settings → Notifications: Do Not Disturb (now, or every day on a schedule), grouping, and per app:
// allow, style (none / banners / alerts), sound and lock screen. Packages (.lpk) use the sandbox's
// "notifications" permission for "allow", the same switch as Privacy & Security. Linux apps notify
// through org.freedesktop.Notifications (server/src/hw/notifyd.c). See docs/SETTINGS.md.
// Sound: Default, None or one of LordOS's sounds (sdk/notifytones.js), heard when chosen.
// All apps at once (GitHub #690, notifyallmodel.js): one setting for every app in the list, said before it is applied (which
// apps and how many) and with Undo after; the other settings of each app stay. A web app's row
// (lordos-web.<app>) shows its Notification sound from Settings → Web apps (the registry's notifySound, one choice for
// both pages) and, when LordOS's sound plays, which one.
import {
  View, Text, useTheme, useLocale, useSettings, Toggle, Segmented, Button, useStore, permsRev, packages, getApp, appName, useLauncherApps,
  notifyPrefs, appNotifyPrefs, setAppNotifyPrefs, setNotifyApps, dndActive, perms, createStore, spacing, typeScale, notify, direction,
  useWebApps, webAppIcon, webAppCall, webAppsModel as M, notifyTones as N, sound, errorText,
} from '@lordos/sdk';
import { useState } from 'react';
import { GroupBox, SettingRow, PopUp, Stack, TimeField, Actions, tint } from './ui.jsx';
import * as All from './notifyallmodel.js';
import { compareNames } from '../../sdk/collate.js';

// Apps that can notify: the ones that already did, LordOS apps that use notifications and packages
// that declare the permission.
const BUILTIN = ['settings', 'backup', 'clock', 'terminal', 'store', 'mail', 'passwords', 'recorder', 'screenshots'];

function AppIcon({ app, linux, web }) {
  const t = useTheme();
  if (web) { const I = webAppIcon(web); return <I size={28} />; }
  if (app?.Icon) return <app.Icon size={28} />;
  if (linux?.Icon) return <linux.Icon size={28} />;
  return <View style={{ width: 28, height: 28, borderRadius: 7, backgroundColor: t.control }} />;
}

function AppRow({ id, name, app, linux, web, tr }) {
  const t = useTheme();
  const [s] = useSettings();
  useStore(permsRev);
  const [open, setOpen] = useState(false);
  const p = appNotifyPrefs(id, s);
  // whose sound: a web app's own choice (registry), then LordOS's sound when it plays one
  const webSound = web ? M.notifySoundOf(web) : null;
  const lordSound = !web || webSound === 'auto' || webSound === 'system';
  const tone = N.toneChoice(p.sound);
  // the switch and the style of what LordOS warns with: the person's to press, as for all the apps at once
  const mine = All.warns(id) || undefined;
  const summary = !p.allow ? tr('prefs.notif.off')
    : [tr(`prefs.notif.style.${p.style}`), web ? tr(`webapps.sound.${webSound}`) : tone !== 'none' ? tr('prefs.notif.sound') : null].filter(Boolean).join(', ');
  const set = (x) => setAppNotifyPrefs(id, x);
  const pickTone = (c) => {
    if (!p.allow) return;
    set({ sound: N.prefOfChoice(c) });
    const play = N.toneOf(N.prefOfChoice(c));
    if (play) sound.play(play);                       // heard when chosen
  };
  const toneOptions = (web ? N.TONE_CHOICES.filter((c) => c !== 'none') : N.TONE_CHOICES).map((c) => [c, tr(`prefs.notif.tone.${c}`)]);
  return (
    <View>
      <SettingRow icon={<AppIcon app={app} linux={linux} web={web} />} label={name} hint={summary} onClick={() => setOpen(!open)}>
        <Text style={{ fontSize: 12, color: t.textDim }}>{open ? '⌃' : '⌄'}</Text>
      </SettingRow>
      {open && (
        <View style={{ paddingBottom: 10, [direction() === 'rtl' ? 'paddingRight' : 'paddingLeft']: 40, gap: 2 }}>
          <SettingRow label={tr('prefs.notif.allow')} hint={app?.package ? tr('prefs.notif.allowPackage') : id === 'clock' ? tr('prefs.notif.alarms') : ''}>
            <Toggle small on={p.allow} final={mine} onChange={(allow) => set({ allow })} />
          </SettingRow>
          <SettingRow label={tr('prefs.notif.styleLabel')} hint={tr(`prefs.notif.styleHint.${p.style}`)} disabled={!p.allow}>
            <Segmented small value={p.style} final={mine} onChange={(style) => p.allow && set({ style })}
              options={['none', 'banner', 'alert'].map((x) => [x, tr(`prefs.notif.style.${x}`)])} />
          </SettingRow>
          {web ? (
            <SettingRow label={tr('webapps.settings.notifySound')} hint={tr(`webapps.sound.${webSound}Hint`)} disabled={!p.allow}>
              <PopUp value={webSound} options={M.NOTIFY_SOUNDS.map((v) => [v, tr(`webapps.sound.${v}`)])}
                onChange={(v) => { if (p.allow) { try { webAppCall('setNotifySound', web.id, v); } catch (e) { notify({ app: 'settings', title: errorText(e) }); } } }} />
            </SettingRow>
          ) : null}
          {lordSound ? (
            <SettingRow label={tr(web ? 'prefs.notif.lordSound' : 'prefs.notif.sound')} disabled={!p.allow}>
              <PopUp value={web && tone === 'none' ? 'default' : tone} options={toneOptions} onChange={pickTone} />
            </SettingRow>
          ) : null}
          <SettingRow label={tr('prefs.notif.lockScreen')} hint={tr('prefs.notif.lockScreenHint')} disabled>
            <Toggle small on={p.lock} onChange={() => {}} />
          </SettingRow>
        </View>
      )}
    </View>
  );
}

// ---- all apps at once ----

const lastAll = createStore(null);     // { key, value, done }: the last change made here, for Undo; kept while the session lasts

// The rows as notifyallmodel.js takes them, read when asked (the settings, the permissions, the web apps' registry).
const appsNow = (rows) => rows.map((r) => ({ id: r.id, prefs: appNotifyPrefs(r.id), raw: notifyPrefs().apps[r.id] || {},
  perm: r.app?.package ? perms.get(r.id, 'notifications') : null, web: r.web ? M.notifySoundOf(r.web) : null }));

const writers = {
  setPerm: (id, v) => perms.set(id, 'notifications', v),
  setWeb: (id, v) => webAppCall('setNotifySound', M.appOfNotifyKey(id), v),
  setApps: setNotifyApps,
};

function AllApps({ rows, tr }) {
  const t = useTheme();
  useStore(permsRev);
  const last = useStore(lastAll);
  const [want, setWant] = useState(null);          // { key, value }: chosen, not applied yet
  const apps = appsNow(rows);
  const labels = {
    allow: [tr('prefs.notif.allow'), [['on', tr('webapps.perm.allow')], ['off', tr('webapps.perm.deny')]]],
    style: [tr('prefs.notif.styleLabel'), ['none', 'banner', 'alert'].map((x) => [x, tr(`prefs.notif.style.${x}`)])],
    sound: [tr('prefs.notif.sound'), N.TONE_CHOICES.map((c) => [c, tr(`prefs.notif.tone.${c}`)])],
  };
  const says = ({ key, value }) => `${labels[key][0]}: ${labels[key][1].find(([v]) => v === value)?.[1] || ''}`;
  const choose = (key, value) => {
    if (value === 'mixed' || value === All.common(apps, key)) { setWant(null); return; }
    setWant({ key, value });
    const play = key === 'sound' ? N.toneOf(N.prefOfChoice(value)) : null;
    if (play) sound.play(play);                       // heard when chosen, as in an app's row
  };
  const plan = want ? All.plan(apps, want.key, want.value) : null;
  const applyNow = () => {
    const now = appsNow(rows), p = All.plan(now, want.key, want.value);
    lastAll.set({ ...want, done: All.apply(All.changesOf(now, p), writers) });
    setWant(null);
  };
  const undo = () => {
    All.apply(All.undoOf(appsNow(rows), last.done), writers);
    lastAll.set(null);
  };
  const row = (key, hint) => {
    const [label, options] = labels[key];
    const now = All.common(apps, key);
    const value = want?.key === key ? want.value : now;
    return (
      <SettingRow key={key} label={label} hint={hint}>
        <PopUp value={value} onChange={(v) => choose(key, v)} options={now === 'mixed' ? [['mixed', tr('prefs.notif.all.mixed')], ['-', ''], ...options] : options} />
      </SettingRow>
    );
  };
  const names = plan ? rows.filter((r) => plan.ids.includes(r.id)).map((r) => r.name).join(', ') : '';
  const dim = { fontSize: typeScale.caption, color: t.textDim, lineHeight: 1.4, textAlign: 'start' };
  return (
    <GroupBox title={tr('prefs.notif.all.title')} footer={tr('prefs.notif.all.footer')}>
      {row('allow')}
      {row('style')}
      {row('sound', tr('prefs.notif.all.soundHint'))}
      <SettingRow label={tr('prefs.notif.lockScreen')} hint={tr('prefs.notif.lockScreenHint')} disabled>
        <Toggle small on onChange={() => {}} />
      </SettingRow>
      {plan ? (
        <View style={{ paddingVertical: spacing.m, gap: spacing.s }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: t.text, textAlign: 'start' }}>{says(want)}</Text>
          <Text style={[dim, { color: t.text }]}>{tr('prefs.notif.all.ask', { count: plan.ids.length })}</Text>
          <Text style={[dim, { numberOfLines: 2, textOverflow: 'ellipsis' }]}>{names}</Text>
          {plan.own ? <Text style={dim}>{tr('prefs.notif.all.own', { count: plan.own })}</Text> : null}
          {All.warningsHidden(plan) ? <Text style={[dim, { color: tint.warn }]}>{tr('prefs.notif.all.offWarn')}</Text> : null}
          {All.alarmsStay(plan) ? <Text style={dim}>{tr('prefs.notif.alarms')}</Text> : null}
          <Actions>
            <Button small label={tr('shell.dialog.cancel')} onClick={() => setWant(null)} />
            <Button small primary label={tr('prefs.notif.all.apply')} disabled={!plan.ids.length} final={All.finalFor(apps, want.key, want.value)} onClick={applyNow} />
          </Actions>
        </View>
      ) : last ? (
        <SettingRow label={says(last)} hint={tr('prefs.notif.all.done', { count: last.done.length })}>
          <Button small label={tr('shell.edit.undo')} final={All.finalFor(apps, last.key, last.value)} onClick={undo} />
        </SettingRow>
      ) : null}
    </GroupBox>
  );
}

export function NotificationsSettings() {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  const launcher = useLauncherApps();
  const linux = launcher.filter((a) => a.kind === 'linux');
  const fps = launcher.filter((a) => a.kind === 'flatpak');
  const webList = useWebApps();
  const p = notifyPrefs(s);
  const patch = (x) => set({ notifications: { ...p, ...x } });
  const now = dndActive();
  // the list: seen + built-in + packages with the permission
  const ids = [...new Set([...p.seen, ...BUILTIN.filter((id) => getApp(id)), ...packages.list().filter((x) => (x.permissions || []).includes('notifications')).map((x) => x.id),
    ...webList.map((e) => M.notifyKey(e.id))])];
  const rows = ids.map((id) => {
    const webId = M.appOfNotifyKey(id);
    if (webId) {
      const e = webList.find((x) => x.id === webId);
      return e ? { id, name: e.name, web: e } : null;
    }
    if (id.startsWith('linux:')) {
      const did = id.slice(6);
      const la = linux.find((a) => a.desktopId === did || a.desktopId.toLowerCase() === did.toLowerCase()) ||
        fps.find((a) => a.flatpakId.toLowerCase() === did.toLowerCase());    // a Flatpak app's desktop-entry is its id
      return { id, name: la?.name || did, linux: la };
    }
    const app = getApp(id);
    return app ? { id, name: appName(app), app } : null;
  }).filter(Boolean).sort((a, b) => compareNames(a.name, b.name));
  const fmt = (m) => { const d = new Date(); d.setHours(Math.floor(m / 60), m % 60, 0, 0); return `${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}`; };
  return (
    <Stack>
      <GroupBox title={tr('prefs.notif.focus')} footer={`${tr('prefs.notif.dndFooter')} ${tr('prefs.notif.alarms')}`}>
        <SettingRow icon={<View style={{ width: 28, height: 28, borderRadius: 7, backgroundColor: '#5e5ce6', alignItems: 'center', justifyContent: 'center' }}>
          <Text style={{ fontSize: 15, color: '#fff' }}>☾</Text></View>}
          label={tr('prefs.notif.dnd')} hint={now ? tr('prefs.notif.dndOnHint') : tr('prefs.notif.dndOffHint')}>
          <Toggle small on={p.dnd === true} onChange={(on) => patch({ dnd: on })} />
        </SettingRow>
        <SettingRow label={tr('prefs.notif.schedule')} hint={p.schedule.on ? tr('prefs.notif.scheduleHint', { from: fmt(p.schedule.from), to: fmt(p.schedule.to) }) : ''}>
          <Toggle small on={p.schedule.on} onChange={(on) => patch({ schedule: { ...p.schedule, on } })} />
        </SettingRow>
        {p.schedule.on && (
          <SettingRow label={tr('prefs.notif.from')}>
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
              <TimeField value={p.schedule.from} onChange={(from) => patch({ schedule: { ...p.schedule, from } })} />
              <Text style={{ fontSize: 12, color: t.textDim }}>{tr('prefs.notif.to')}</Text>
              <TimeField value={p.schedule.to} onChange={(to) => patch({ schedule: { ...p.schedule, to } })} />
            </View>
          </SettingRow>
        )}
      </GroupBox>
      <GroupBox>
        <SettingRow label={tr('prefs.notif.grouping')} hint={tr('prefs.notif.groupingHint')}>
          <PopUp value={p.grouping} onChange={(grouping) => patch({ grouping })} options={[['app', tr('prefs.notif.byApp')], ['off', tr('prefs.notif.noGrouping')]]} />
        </SettingRow>
        <SettingRow label={tr('prefs.notif.test')}>
          <Button small label={tr('prefs.notif.testButton')} onClick={() => notify({ app: 'settings', title: tr('prefs.notif.testTitle'), body: tr('prefs.notif.testBody') })} />
        </SettingRow>
      </GroupBox>
      {rows.length ? <AllApps rows={rows} tr={tr} /> : null}
      <GroupBox title={tr('prefs.notif.apps')} footer={tr('prefs.notif.appsFooter')}>
        {rows.map((r) => <AppRow key={r.id} {...r} tr={tr} />)}
      </GroupBox>
    </Stack>
  );
}

