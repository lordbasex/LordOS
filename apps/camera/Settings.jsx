// Settings.jsx — the Camera's settings, in a window of its own (sdk/settingswindow.jsx, sdk/sourcepicker.jsx): which camera
// it uses, with its picture, and which microphone its videos are recorded with. Opened by the app menu's Settings… (❖,)
// and by the gear over the picture.
import { SettingsWindow, SettingsHead, MicCard, CameraCard, useAppWindow, useSettings, windows, wm, appName, getApp, t as tr } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { APP, prefs, setPrefs, useCameraSource } from './source.js';

export function openSettings() {
  const id = `${APP}#settings`;
  const fresh = !windows.get().some((w) => w.id === id);
  wm.open(APP, { instance: 'settings', args: { settings: 'cam' } });
  if (fresh) { wm.resize(id, 840, 580); wm.center(id); }
}
export const settingsTitle = () => tr('sources.title', { app: appName(getApp(APP)) });

export function CameraSettings() {
  const { id } = useAppWindow();
  const [sec, setSec] = useState('cam');
  const [s] = useSettings();
  const c = prefs(s);
  const src = useCameraSource();
  useEffect(() => { wm.setTitle(id, settingsTitle()); });
  const sections = [
    { id: 'cam', title: tr('privacy.perm.camera'), hint: tr('sources.cameraCamHint') },
    { id: 'mic', title: tr('privacy.perm.microphone'), hint: tr('sources.cameraMicHint') },
  ];
  return (
    <SettingsWindow sections={sections} value={sec} onChange={setSec}>
      {sec === 'cam' ? <>
        <SettingsHead title={tr('privacy.perm.camera')} text={tr('sources.cameraCamText')} />
        <CameraCard app={APP} cams={src.cams} value={c.key || ''} name={c.keyName} onChange={(key, keyName) => setPrefs({ key, keyName })}
          media={src.id} msg={src.player.error ? tr('studio.busy') : null} />
      </> : <>
        <SettingsHead title={tr('privacy.perm.microphone')} text={tr('recorder.set.micText')} />
        <MicCard app={APP} label={tr('recorder.set.source')} value={c.mic || ''} name={c.micName} onChange={(mic, micName) => setPrefs({ mic, micName })} />
      </>}
    </SettingsWindow>
  );
}
