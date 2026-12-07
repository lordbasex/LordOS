// Settings → Keyboard → App shortcuts (GitHub #310; sdk/appshortcuts.js, docs/SHORTCUTS.md "App shortcuts"): a key
// combination that opens an installed app, or brings its window to the front. The person picks the app from the
// launcher's own list (never a command or a path) and records the keys in the same field as a Linux app's global
// shortcut. None exist until one is added.
import { useState } from 'react';
import {
  View, Text, useTheme, Button, Toggle, SearchField, ScrollView, KeyComboField, useLauncherApps, spacing, typeScale,
  useAppShortcuts, checkAppShortcut, appShortcutShadowed, addAppShortcut, removeAppShortcut, setAppShortcutKeys, setAppShortcutFocus,
  appShortcutPickable, appShortcutApp, APP_SHORTCUTS_MAX, LetterIcon, useStore, shortcutsRev, comboLabel,
} from '@lordos/sdk';
import { Section, SettingRow, Actions } from './ui.jsx';

function Picker({ apps, onPick }) {
  const t = useTheme();
  const [q, setQ] = useState('');
  const needle = q.trim().toLowerCase();
  const shown = (needle ? apps.filter((a) => String(a.name).toLowerCase().includes(needle)) : apps).slice(0, 300);
  return (
    <View style={{ gap: spacing.s, paddingVertical: spacing.s }}>
      <SearchField value={q} onChange={setQ} autoFocus />
      <View style={{ height: 220, borderRadius: 8, border: `1px solid ${t.separator}`, backgroundColor: t.mode === 'dark' ? 'rgba(0,0,0,0.12)' : '#ffffff' }}>
        <ScrollView style={{ padding: 4 }}>
          {shown.map((a) => {
            const Icon = a.Icon || LetterIcon;
            return (
              <View key={`${a.kind}:${a.id}`} onClick={() => onPick(a)} accessibilityRole="button" accessibilityLabel={a.name}
                style={{ height: 28, flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.s, borderRadius: 5 }}>
                <Icon size={18} name={a.name} />
                <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, color: t.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{a.name}</Text>
              </View>
            );
          })}
        </ScrollView>
      </View>
    </View>
  );
}

export function AppShortcutsSettings({ tr }) {
  const t = useTheme();
  const list = useAppShortcuts();
  const apps = useLauncherApps();
  useStore(shortcutsRev);                 // the theme's own keys changed: a row may be shadowed now
  const [adding, setAdding] = useState(false);
  return (
    <Section title={tr('settings.kb.appshort.title')} footer={tr('settings.kb.appshort.hint')}>
      {!list.length && !adding ? <SettingRow label={tr('settings.kb.appshort.empty')} /> : null}
      {list.map((b, i) => {
        const app = appShortcutApp(b, apps);
        const Icon = app?.Icon || LetterIcon;
        const hint = !app ? tr('settings.kb.appshort.missing', { app: b.name })
          : appShortcutShadowed(b) ? tr('shell.portalShortcuts.problem.shell', { keys: comboLabel(b.keys) }) : undefined;
        return (
          <View key={`${b.kind}:${b.id}`}>
            <SettingRow icon={<Icon size={20} name={app?.name || b.name} />} label={app?.name || b.name} hint={hint}>
              <KeyComboField th={t} value={b.keys} check={checkAppShortcut(i)} onChange={(c) => setAppShortcutKeys(i, c)} />
              <Button small label="−" onClick={() => removeAppShortcut(i)} />
            </SettingRow>
            <SettingRow label={tr('settings.kb.appshort.focus')} labelStyle={{ fontSize: typeScale.caption, color: t.textDim }} minHeight={28}>
              <Toggle small on={b.focus !== false} onChange={(v) => setAppShortcutFocus(i, v)} />
            </SettingRow>
          </View>
        );
      })}
      {adding ? <Picker apps={appShortcutPickable(apps, list)} onPick={(a) => { addAppShortcut(a); setAdding(false); }} /> : null}
      <Actions>
        <Button small label={tr('settings.kb.appshort.add')} disabled={list.length >= APP_SHORTCUTS_MAX} onClick={() => setAdding(!adding)} />
      </Actions>
    </Section>
  );
}
