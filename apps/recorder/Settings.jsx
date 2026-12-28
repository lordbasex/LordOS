// Settings.jsx — Voice Recorder's settings, in a window of its own with Machines Settings' look (sdk/settingswindow.jsx).
// Opened by the app menu's Settings… (❖,) and by the gear over the list. Microphone: what it records with. Recordings:
// the format Export offers first and the folder. Kept in settings.recorder { mic, micName, format }.
import { Text, View, Segmented, Dropdown, SettingsWindow, SettingsHead, SettingsCard, SettingsRow, PillButton, useWindowPalette, useAppWindow, useWindowWidth,
  useSettings, settings, useStore, createStore, useSound, windows, wm, fs, userDirs, openFolder, t as tr } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { recorderPrefs, micsOf, micLabel, isVoice, systemMic, micToUse, micNamed, micInUse } from './micmodel.js';

const SECTIONS = ['mic', 'files'];
// the recording under way in the Recorder's window, { app, source }, or null
export const recordingNow = createStore(null);
export const setPrefs = (patch) => settings.set({ recorder: { ...recorderPrefs(settings.get().recorder), ...patch } });
export const micText = (m) => micLabel(m, tr('studio.micVoice'));
export const recordingsDir = () => `${userDirs().music}/${tr('recorder.folder')}`;
// the folder of the recordings, made if it isn't there
export function dir() {
  const d = recordingsDir();
  try { fs.mkdir(userDirs().music); } catch (e) { /* already there */ }
  try { fs.mkdir(d); } catch (e) { /* already there */ }
  return d;
}

export function openSettings() {
  const id = 'recorder#settings';
  const fresh = !windows.get().some((w) => w.id === id);
  wm.open('recorder', { instance: 'settings', args: { settings: 'mic' } });
  if (fresh) { wm.resize(id, 840, 520); wm.center(id); }
}

export function RecorderSettings({ section }) {
  const { id } = useAppWindow();
  const [sec, setSec] = useState(SECTIONS.includes(section) ? section : 'mic');
  useEffect(() => { wm.setTitle(id, tr('recorder.set.title')); });
  const sections = [
    { id: 'mic', title: tr('privacy.perm.microphone'), hint: tr('recorder.set.micHint') },
    { id: 'files', title: tr('recorder.folder'), hint: tr('recorder.set.filesHint') },
  ];
  return <SettingsWindow sections={sections} value={sec} onChange={setSec}>{sec === 'mic' ? <Mic /> : <Files />}</SettingsWindow>;
}

function Mic() {
  const p = useWindowPalette();
  const st = useSound();
  const [all] = useSettings();
  const pr = recorderPrefs(all.recorder);
  const rec = useStore(recordingNow);
  const w = useWindowWidth() || 840;
  const mics = micsOf(st);
  const { source, missing } = micToUse(st, pr.mic);
  const sys = systemMic(st);
  const width = Math.max(200, Math.min(460, w - (w < 760 ? 70 : 350)));
  // in a narrow window the two together would be cut: "In use now" has the name whole
  const sysText = sys && width >= 440 ? tr('recorder.set.system', { name: micText(sys) }) : tr('recorder.set.systemNone');
  const inUse = rec ? micInUse(st, rec.app, rec.source) : micNamed(st, source);
  const gone = pr.micName || pr.mic;
  const choose = (name) => setPrefs({ mic: name, micName: name ? mics.find((m) => m.name === name)?.description || '' : '' });
  return <>
    <SettingsHead title={tr('privacy.perm.microphone')} text={tr('recorder.set.micText')} />
    <SettingsCard>
      <SettingsRow label={tr('recorder.set.source')} note={missing ? tr('recorder.set.missing', { name: gone }) : rec && rec.source !== source ? tr('recorder.set.next') : null}>
        <Dropdown width={width} value={source} onChange={choose}
          options={[['', sysText], ...mics.map((m) => [m.name, micText(m)])]} />
        {mics.some(isVoice) ? <Text style={{ fontSize: 12, lineHeight: 1.4, color: p.dim, textAlign: 'start' }}>{tr('recorder.set.noise', { name: tr('studio.micVoice') })}</Text> : null}
      </SettingsRow>
      <SettingsRow label={tr('recorder.set.inUse')} last>
        <Text style={{ fontSize: 14, fontWeight: 600, color: p.text, textAlign: 'start' }}>{inUse ? micText(inUse) : tr('recorder.set.noMic')}</Text>
      </SettingsRow>
    </SettingsCard>
  </>;
}

function Files() {
  const p = useWindowPalette();
  const [all] = useSettings();
  const pr = recorderPrefs(all.recorder);
  const home = fs.home();
  const d = recordingsDir();
  return <>
    <SettingsHead title={tr('recorder.folder')} />
    <SettingsCard>
      <SettingsRow label={tr('recorder.set.format')}>
        <View style={{ alignSelf: 'flex-start' }}><Segmented small value={pr.format} onChange={(format) => setPrefs({ format })} options={FORMAT_NAMES} /></View>
      </SettingsRow>
      <SettingsRow label={tr('recorder.set.where')} last>
        {/* a path reads from the left in every language */}
        <Text style={{ fontSize: 13, color: p.dim, direction: 'ltr', alignSelf: 'flex-start' }}>{home && d.startsWith(`${home}/`) ? `~${d.slice(home.length)}` : d}</Text>
        <View style={{ alignSelf: 'flex-start' }}><PillButton label={tr('recorder.set.open')} onClick={() => openFolder(dir())} /></View>
      </SettingsRow>
    </SettingsCard>
  </>;
}
export const FORMAT_NAMES = [['opus', 'Opus'], ['mp3', 'MP3'], ['wav', 'WAV']];
