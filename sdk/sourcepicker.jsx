// sourcepicker.jsx — the microphone or camera an app uses, chosen the same way in every app's settings window (Voice
// Recorder, Camera, Screenshots, LordOS Studio) and in Personal Voice. The rule is sdk/sourcemodel.js's: the system's
// microphone or "Automatic" first, with what that is now; a chosen one that is unplugged stays in the list, said.
//
//   <MicCard app value name onChange(id, name)>      a card: the microphone, and its level
//   <MicLine app value name onChange>                the same in one block, for a sheet inside Settings
//   <CameraCard app cams value name onChange media>  a card: the camera, and its picture (the app's own open source)
//   <LevelMeter name app>                            a microphone's level, heard only while it is on screen
//
// The three are the person's at every level of Hands (DenyView 'never'), whatever window they are in; what onChange
// saves goes through sdk/handsdeny.js capturePatch as well.
import { View, Text, MediaView } from '@lordos/runtime';
import { Dropdown } from './controls.jsx';
import { SettingsCard, SettingsRow, PillButton, useWindowPalette } from './settingswindow.jsx';
import { useAppWindow, Button } from './components.jsx';
import { useWindowWidth } from './narrow.jsx';
import { useSound, useMicLevel } from './sound.js';
import { perms, permsRev, requestPermission } from './privacy.js';
import { useStore } from './store.js';
import { useTheme } from './theme.js';
import { micChoice, cameraChoice, isVoice } from './sourcemodel.js';
import { DenyView } from './handsscope.js';
import { windows, wm, getApp } from './windows.js';
import { t, appName } from './i18n.js';

const DOTS = 18, HOT = 3;
const WHOLE = 440;   // a narrower pop-up would cut the automatic one's name; MicCard's "In use now" has it whole then
const nameOf = (app) => appName(getApp(app));
// row: 'microphone' or 'camera', the row of Settings → Privacy with that permission
const openPrivacy = (row) => wm.open('settings', { args: { section: 'privacy', page: row, nonce: Date.now() } });

function Note({ children, warn }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', gap: 8 }}>
      {warn ? <View style={{ width: 8, height: 8, borderRadius: 4, marginTop: 4, backgroundColor: '#ff9f0a' }} /> : null}
      <Text style={{ flex: 1, fontSize: 12, lineHeight: 1.4, color: warn ? th.text : th.textDim, textAlign: 'start' }}>{children}</Text>
    </View>
  );
}
const Action = ({ label, onClick, small }) => (
  <View style={{ alignSelf: 'flex-start' }}>{small ? <Button small label={label} onClick={onClick} /> : <PillButton label={label} onClick={onClick} />}</View>
);
const Denied = ({ text, small, row }) => <><Note warn>{text}</Note><Action small={small} label={t('screenshots.refused.open')} onClick={() => openPrivacy(row)} /></>;

// A microphone's level. app: the app it is for: nothing is heard before the person allows that app the microphone, and
// lord-server checks it too; without it (Settings → Sound) it is the computer's own. It stops with its window, and while
// that window is minimized.
export function LevelMeter({ name, app, small }) {
  const th = useTheme();
  const { id, focused } = useAppWindow() || {};
  const away = useStore(windows, (ws) => ws.some((w) => w.id === id && w.minimized));
  const n = small ? DOTS - 2 : DOTS, d = small ? 8 : 9;
  const { state, level, retry } = useMicLevel(name, { app, on: !away, front: focused !== false });
  if (state === 'refused') return <Action small={small} label={t('sources.try')} onClick={retry} />;
  const lit = Math.round(level * n);
  return (
    <View style={{ gap: 6 }}>
      {/* a level grows to the right in every language, as Settings → Sound's */}
      <View style={{ flexDirection: 'row', gap: 3, direction: 'ltr', alignSelf: 'flex-start' }}>
        {Array.from({ length: n }, (_, i) => (
          <View key={i} style={{ width: d, height: d, borderRadius: d / 2, backgroundColor: i < lit ? (i >= n - HOT ? '#ff453a' : '#30d158') : th.mode === 'dark' ? 'rgba(255,255,255,0.16)' : 'rgba(0,0,0,0.12)' }} />
        ))}
      </View>
      {state === 'waiting' ? <Note>{t('sources.elsewhere')}</Note> : null}
    </View>
  );
}

// The level with what stands in its place: the permission not given, or not asked for yet
function Level({ app, now, small, children }) {
  useStore(permsRev);
  const may = perms.get(app, 'microphone');
  if (may === 'deny') return <Denied small={small} row="microphone" text={t('sources.deniedMic', { app: nameOf(app) })} />;
  if (may !== 'allow') return <><Note>{t('sources.askNote', { app: nameOf(app) })}</Note><Action small={small} label={t('sources.try')} onClick={() => requestPermission(app, 'microphone')} /></>;
  return <><LevelMeter name={now.id} app={app} small={small} />{children}</>;
}

// The pop-up: the automatic one with what it is now where that fits, each one by its whole name, and the chosen one
// that isn't connected. s: micChoice's or cameraChoice's; onChange(id, name)
// shorten: the card says what is in use below, so a narrow pop-up needn't
function Picker({ s, value, onChange, width, small, shorten, auto, autoShort, none }) {
  if (!s.list.length && !s.missing) return <Dropdown small={small} width={width} value="" onChange={() => {}} disabled options={[['', none]]} />;
  const saved = s.missing ? value : s.chosen?.id || '';
  const opts = [['', s.auto && (!shorten || width >= WHOLE) ? auto(s.auto.label) : autoShort], ...s.list.map((m) => [m.id, m.label])];
  if (s.missing) opts.push([MISSING, t('sources.gone', { name: s.name })]);
  return <Dropdown small={small} width={width} value={s.missing ? MISSING : saved} options={opts}
    onChange={(id) => id !== MISSING && onChange(id, s.list.find((m) => m.id === id)?.label || '')} />;
}
// (a list entry of its own: another camera may be in the chosen one's port now, with the same id)
const MISSING = '\u0000missing';
const micTexts = () => ({ auto: (name) => t('recorder.set.system', { name }), autoShort: t('recorder.set.systemNone'), none: t('recorder.set.noMic') });
const camTexts = () => ({ auto: (name) => t('sources.autoCam', { name }), autoShort: t('sources.autoCamShort'), none: t('camera.none') });
// the warning about the unplugged one goes first; nothing to choose from says what to do
function MicNotes({ s, note, voice }) {
  return <>
    {s.missing && s.now ? <Note warn>{t('recorder.set.missing', { name: s.name })}</Note> : null}
    {!s.now && !s.list.length ? <Note>{t('sources.plugMic')}</Note> : null}
    {isVoice({ name: s.now?.id }) ? <Note>{t('recorder.set.noise', { name: voice })}</Note> : null}
    {note ? <Note>{note}</Note> : null}
  </>;
}

// a control as wide as the settings window lets it be (its sections at the side, or above when it is narrow)
export function useFieldWidth(max = 460) {
  const w = useWindowWidth() || 840;
  return Math.max(200, Math.min(max, w - (w < 760 ? 70 : 350)));
}

// app: whose permission; value, name: the saved microphone and its name; inUse: the one a recording under way reads
// ({ id, label }), when it isn't the one of the next recording; before: rows of the app's own over it
export function MicCard({ app, value, name, onChange, label, note, inUse, before }) {
  const p = useWindowPalette();
  const voice = t('studio.micVoice');
  const s = micChoice(useSound(), value, name, voice);
  const now = inUse || s.now;
  return (
    <DenyView handsDeny="never"><SettingsCard>
      {before}
      <SettingsRow label={label || t('privacy.perm.microphone')} last={!now}>
        <Picker shorten s={s} value={value} width={useFieldWidth()} onChange={onChange} {...micTexts()} />
        <MicNotes s={s} note={note} voice={voice} />
      </SettingsRow>
      {now ? (
        <SettingsRow label={t('recorder.set.inUse')} last>
          <Text style={{ fontSize: 14, fontWeight: 600, color: p.text, textAlign: 'start' }}>{now.label}</Text>
          <Level app={app} now={now}><Note>{t('sources.levelNote')}</Note></Level>
        </SettingsRow>
      ) : null}
    </SettingsCard></DenyView>
  );
}

export function MicLine({ app, value, name, onChange, width = 356 }) {
  const th = useTheme();
  const voice = t('studio.micVoice');
  const s = micChoice(useSound(), value, name, voice);
  return (
    <DenyView handsDeny="never" style={{ gap: 8, padding: 10, borderRadius: 8, backgroundColor: th.hover }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
        <Text style={{ flex: 1, fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('privacy.perm.microphone')}</Text>
        <Picker small s={s} value={value} width={width} onChange={onChange} {...micTexts()} />
      </View>
      <MicNotes s={s} voice={voice} />
      {s.now ? <Level small app={app} now={s.now}><Note>{t('sources.tryIt')}</Note></Level> : null}
    </DenyView>
  );
}

// cams: useCameras()'s list, without what the app can't use; media: the source the app already has open (a camera is
// opened once); msg: what to say in the picture's place
export function CameraCard({ app, cams, value, name, onChange, label, media, msg }) {
  useStore(permsRev);
  const s = cameraChoice(cams, value, name);
  const width = useFieldWidth();
  const pw = width < 460 ? 232 : 336;
  const denied = perms.get(app, 'camera') === 'deny';
  const say = msg || (!media ? t('studio.starting') : null);
  return (
    <DenyView handsDeny="never"><SettingsCard>
      <SettingsRow label={label || t('privacy.perm.camera')} last={!s.now && !denied}>
        {cams ? <Picker s={s} value={value} width={width} onChange={onChange} {...camTexts()} /> : null}
        {s.missing && s.now ? <Note warn>{t('sources.goneCam', { name: s.name, now: s.now.label })}</Note> : null}
        {cams && !s.list.length ? <Note>{t('camera.noneHint')}</Note> : null}
      </SettingsRow>
      {denied ? <SettingsRow label={t('sources.preview')} last><Denied row="camera" text={t('sources.deniedCam', { app: nameOf(app) })} /></SettingsRow> : s.now ? (
        <SettingsRow label={t('sources.preview')} last>
          <View style={{ width: pw, height: Math.round(pw * 9 / 16), borderRadius: 10, overflow: 'hidden', backgroundColor: '#000', alignItems: 'center', justifyContent: 'center', direction: 'ltr' }}>
            {media && !say ? <MediaView media={media} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }} /> : null}
            {say ? <Text style={{ fontSize: 12, color: 'rgba(235,235,245,0.75)', textAlign: 'center', paddingHorizontal: 16 }}>{say}</Text> : null}
          </View>
          <Note>{t('sources.previewNote')}</Note>
        </SettingsRow>
      ) : null}
    </SettingsCard></DenyView>
  );
}
