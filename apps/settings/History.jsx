// What this computer remembers for the person, with a way to clear it or turn it off (GitHub #638): Settings → Privacy →
// History (Search and the recent apps) and Settings → Battery (the battery's history). Everything here stays on this computer.
import { View, Text, Button, Toggle, useTheme, useLocale, useSettings, dockPrefs, setSearchHistory, clearSearchHistory, errorText, spacing, typeScale } from '@lordos/sdk';
import { useState } from 'react';
import { Section, SettingRow, Actions } from './ui.jsx';

// One switch for writing the recent apps down and for showing them, in the Dock and in Classic's Start menu
// (sdk/dockmodel.js recentsOn). Also in Desktop & Dock.
export function RecentAppsRow() {
  const { t: tr } = useLocale();
  const [s, set] = useSettings();
  return (
    <SettingRow label={tr('settings.dock.recents')} hint={tr('settings.dock.recentsHint')}>
      <Toggle small on={dockPrefs(s).dockRecents} onChange={(dockRecents) => set({ dockRecents })} />
    </SettingRow>
  );
}

export function HistorySection() {
  const { t: tr } = useLocale();
  const [s] = useSettings();
  const [note, setNote] = useState('');
  const say = (p) => p.then(() => setNote(tr('settings.history.cleared')), (e) => setNote(errorText(e)));
  const on = s.searchHistory !== false;
  return (
    <Section title={tr('settings.history.title')}>
      <SettingRow label={tr('settings.history.search')} hint={tr('settings.history.searchHint')}>
        <Toggle small on={on} onChange={(v) => { if (v) { setNote(''); setSearchHistory(true); } else say(setSearchHistory(false)); }} />
      </SettingRow>
      <SettingRow label={tr('settings.history.clear')} hint={note || undefined}>
        <Button small final label={tr('settings.clipboard.clearAll')} onClick={() => say(clearSearchHistory())} />
      </SettingRow>
      <RecentAppsRow />
    </Section>
  );
}

// lord.power.clearHistory(): deletes that one file. It takes the cycles LordOS counted with it, so it asks first.
export function BatteryHistory({ onCleared }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [ask, setAsk] = useState(false);
  const [note, setNote] = useState('');
  if (typeof lord === 'undefined' || typeof lord.power?.clearHistory !== 'function') return null;
  const clear = () => {
    setAsk(false);
    try { lord.power.clearHistory(); setNote(tr('settings.history.cleared')); } catch (e) { setNote(errorText(e)); }
    onCleared();
  };
  return (
    <Section>
      {ask ? (
        <View style={{ gap: spacing.s, paddingVertical: spacing.s }}>
          <Text style={{ fontSize: typeScale.callout, color: t.text, lineHeight: 1.4, textAlign: 'start' }}>{tr('prefs.battery.clearAsk')}</Text>
          <Actions>
            <Button label={tr('settings.dock.resetCancel')} onClick={() => setAsk(false)} />
            <Button primary final label={tr('settings.clipboard.clearAll')} onClick={clear} />
          </Actions>
        </View>
      ) : (
        <SettingRow label={tr('prefs.battery.clear')} hint={note || tr('prefs.battery.clearHint')}>
          <Button small final label={tr('settings.clipboard.clearAll')} onClick={() => { setNote(''); setAsk(true); }} />
        </SettingRow>
      )}
    </Section>
  );
}
