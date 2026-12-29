// Settings.jsx — Screenshots' settings, in a window of its own (sdk/settingswindow.jsx, sdk/sourcepicker.jsx): the microphone
// a screen recording is made with, and what the Print Screen key does. Opened
// by Options → Settings… in the toolbar. Kept in settings.screenshots with the toolbar's own options (toolbarmodel.js).
import { View, Dropdown, Toggle, SettingsWindow, SettingsHead, SettingsCard, SettingsRow, MicCard, useAppWindow, useSettings, windows, wm, appName, getApp, t as tr } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { APP, setOptions } from './state.js';
import { normalizeOptions, PRINT_KEY } from './toolbarmodel.js';

export function openSettings() {
  const id = `${APP}#settings`;
  const fresh = !windows.get().some((w) => w.id === id);
  wm.open(APP, { instance: 'settings', args: { settings: 'mic' } });
  if (fresh) { wm.resize(id, 840, 520); wm.center(id); }
}

export function ShotSettings() {
  const { id } = useAppWindow();
  const [sec, setSec] = useState('mic');
  const [s] = useSettings();
  const o = normalizeOptions(s.screenshots);
  useEffect(() => { wm.setTitle(id, tr('sources.title', { app: appName(getApp(APP)) })); });
  const sections = [
    { id: 'mic', title: tr('privacy.perm.microphone'), hint: tr('sources.shotsMicHint') },
    { id: 'keys', title: tr('settings.section.keyboard'), hint: tr('screenshots.opt.printKey') },
  ];
  return (
    <SettingsWindow sections={sections} value={sec} onChange={setSec}>
      {sec === 'mic' ? <>
        <SettingsHead title={tr('privacy.perm.microphone')} text={tr('recorder.set.micText')} />
        <MicCard app={APP} label={tr('recorder.set.source')} value={o.micSource} name={o.micName} onChange={(micSource, micName) => setOptions({ micSource, micName })}
          before={<SettingsRow label={tr('sources.shotsWith')}><View style={{ alignSelf: 'flex-start' }}><Toggle on={o.mic} onChange={(mic) => setOptions({ mic })} /></View></SettingsRow>} />
      </> : <>
        <SettingsHead title={tr('settings.section.keyboard')} />
        <SettingsCard>
          <SettingsRow label={tr('screenshots.opt.printKey')} last>
            <Dropdown width={300} value={o.printKey} onChange={(printKey) => setOptions({ printKey })} options={PRINT_KEY.map((k) => [k, tr(`screenshots.opt.printKey.${k}`)])} />
          </SettingsRow>
        </SettingsCard>
      </>}
    </SettingsWindow>
  );
}
