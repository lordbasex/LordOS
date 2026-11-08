// Settings → Keyboard and Mouse & Trackpad, Devices: each connected keyboard (or mouse) with its special keys (or
// extra buttons), what each one does, and "Press a key…" to add any other key or button of that device. The
// choices are saved per device (vendor:product) in settings.inputDevices (sdk/hiddevices.js); an action is one of a
// closed list, a LordOS app or a shortcut of the shell, never a command. See docs/SHORTCUTS.md.
import {
  View, Text, useTheme, useLocale, useSettings, useStore, Button, spacing, typeScale, hidDevices, refreshDevices, devicePrefs, setKeyAction,
  resetDevice, startCapture, stopCapture, KEY_ACTIONS, deviceKeys, isButton, listApps, appName, getApp, shortcutList, shortcutsRev,
} from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { Section, SettingRow, Note, PopUp } from './ui.jsx';

// A key cap, or a mouse drawn with views (🖱 is a color emoji on the system fonts).
function DeviceGlyph({ kind }) {
  const t = useTheme();
  if (kind === 'mouse') {
    return (
      <View style={{ width: 26, height: 26, alignItems: 'center', justifyContent: 'center', direction: 'ltr' }}>
        <View style={{ width: 14, height: 21, borderRadius: 7, border: `1.5px solid ${t.textDim}` }} />
        <View style={{ position: 'absolute', top: 5, width: 1.5, height: 5, borderRadius: 1, backgroundColor: t.textDim }} />
      </View>
    );
  }
  return (
    <View style={{ width: 26, height: 26, alignItems: 'center', justifyContent: 'center' }}>
      <Text style={{ fontSize: 18, color: t.textDim }}>⌨</Text>
    </View>
  );
}

// The name of a key or button: the catalog's, F13–F24, or its code.
function keyLabel(tr, row) {
  if (row.id && /^f\d+$/.test(row.id)) return tr('settings.devices.key.fn', { n: row.id.slice(1) });
  if (row.id) return tr(`settings.devices.key.${row.id}`);
  return tr(isButton(row.code) ? 'settings.devices.key.button' : 'settings.devices.key.code', { code: row.code });
}

function actionLabel(tr, action, shortcuts) {
  if (action === 'pass') return tr('settings.devices.pass');
  if (action.startsWith('app:')) return tr('settings.devices.openApp', { app: appName(getApp(action.slice(4))) || action.slice(4) });
  if (action.startsWith('shortcut:')) return shortcuts.get(action.slice(9)) || action.slice(9);
  return tr(`settings.devices.action.${action}`);
}

// The pop-up's options: the default first, then the actions, the apps and the shell's shortcuts.
function actionOptions(tr, def, current, shortcuts) {
  const apps = listApps().filter((a) => !a.package).map((a) => [`app:${a.id}`, appName(a)]).sort((a, b) => a[1].localeCompare(b[1]));
  const opts = [
    ['default', tr('settings.devices.default', { action: actionLabel(tr, def, shortcuts) })], ['-'],
    ...KEY_ACTIONS.map((a) => [a, actionLabel(tr, a, shortcuts)]), ['-'],
    ...apps, ['-'],
    ...[...shortcuts].map(([id, label]) => [`shortcut:${id}`, label]),
  ];
  // a choice saved earlier that is not offered now (an app since removed) still shows as itself
  if (current && !opts.some(([v]) => v === current)) opts.push(['-'], [current, actionLabel(tr, current, shortcuts)]);
  return opts;
}

function DeviceRows({ dev, prefs, shortcuts }) {
  const { t: tr } = useLocale();
  const t = useTheme();
  const [capturing, setCapturing] = useState(false);
  const [refused, setRefused] = useState(false);
  const assigned = prefs[dev.id]?.keys || {};
  const rows = deviceKeys(dev, dev.profile, assigned, dev.kind);
  useEffect(() => () => stopCapture(), []);
  const capture = () => {
    if (capturing) { stopCapture(); setCapturing(false); return; }
    setRefused(false);
    setCapturing(true);
    startCapture(dev.id, (r) => {
      if (!r) { setCapturing(false); return; }              // Esc
      if (r.refused) { setRefused(true); return; }           // a key that types: wait for another
      setCapturing(false);
      setRefused(false);
      // a key or button not listed yet appears with "Nothing", ready to choose
      if (!assigned[String(r.code)] && !rows.some((x) => x.code === r.code)) setKeyAction(dev.id, r.code, 'none');
    });
  };
  const mouse = dev.kind === 'mouse';
  return (
    <Section icon={<DeviceGlyph kind={dev.kind} />} title={dev.name || dev.id}
      footer={dev.profile ? tr('settings.devices.known', { id: dev.id }) : tr('settings.devices.generic', { id: dev.id })}>
      {rows.length === 0 && <Text style={{ fontSize: typeScale.caption, color: t.textDim, paddingVertical: spacing.s, textAlign: 'start' }}>{tr(mouse ? 'settings.devices.noButtons' : 'settings.devices.noKeys')}</Text>}
      {rows.map((row) => (row.info ? (
        <SettingRow key={row.id} label={keyLabel(tr, row)}>
          <Text style={{ fontSize: typeScale.caption, color: t.textDim, textAlign: 'end' }}>{tr(`settings.devices.info.${row.info}`)}</Text>
        </SettingRow>
      ) : (
        <SettingRow key={row.code} label={keyLabel(tr, row)}>
          <PopUp width={230} value={row.assigned || 'default'} options={actionOptions(tr, row.def, row.assigned, shortcuts)}
            onChange={(v) => setKeyAction(dev.id, row.code, v === 'default' ? null : v)} />
        </SettingRow>
      )))}
      {capturing && <Note>{tr(refused ? 'settings.devices.refused' : 'settings.devices.capturing', { name: dev.name || dev.id })}</Note>}
      <View style={{ flexDirection: 'row', gap: spacing.s, paddingVertical: spacing.s, justifyContent: 'flex-end' }}>
        {Object.keys(assigned).length > 0 && <Button small label={tr('settings.devices.reset')} onClick={() => resetDevice(dev.id)} />}
        <Button small label={tr(capturing ? 'settings.devices.cancel' : mouse ? 'settings.devices.captureButton' : 'settings.devices.capture')} onClick={capture} />
      </View>
    </Section>
  );
}

// kind: 'keyboard' (Settings → Keyboard) or 'mouse' (Mouse & Trackpad).
export function DevicesSection({ kind }) {
  const { t: tr } = useLocale();
  const [s] = useSettings();
  useStore(shortcutsRev);
  const all = useStore(hidDevices);
  useEffect(() => {
    refreshDevices();
    const id = setInterval(refreshDevices, 2000);          // plugged in or out while the page is open
    return () => clearInterval(id);
  }, []);
  const prefs = devicePrefs(s);
  const shortcuts = new Map(shortcutList().flatMap((g) => g.items.map((x) => [x.id, x.label])));
  const list = all.filter((d) => d.kind === kind);
  return (
    <>
      <Section title={tr('settings.devices.title')} footer={tr(kind === 'mouse' ? 'settings.devices.hintMouse' : 'settings.devices.hintKeyboard')} />
      {list.length === 0 && <Note>{tr(kind === 'mouse' ? 'settings.devices.noneMouse' : 'settings.devices.noneKeyboard')}</Note>}
      {list.map((d) => <DeviceRows key={`${d.id}/${d.kind}`} dev={d} prefs={prefs} shortcuts={shortcuts} />)}
    </>
  );
}
