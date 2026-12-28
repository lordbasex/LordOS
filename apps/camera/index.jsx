// Camera: webcam preview (V4L2), photos and videos (our own design, in the style of desktop camera
// apps). lord-server opens the device after the camera permission; lord-media (sandboxed) reads
// and encodes it. Photos and videos go to ~/Pictures/Camera. Which camera, and which microphone its videos are recorded
// with, are chosen in Settings.jsx; source.js keeps the one open camera of the two windows.
//
// The window is always dark, like a viewfinder: the controls below the preview don't follow the
// light theme.
import {
  View, Text, Image, MediaView, Toggle, useKeyboard, wm,
  t as tr, errorText, media, useThumb, userDirs, fs, mediaFormatTime, settings, useSettings, SkinHeader, appName, getApp, useAppWindow, soundState, micToUse,
} from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { APP, prefs, setPrefs, setRecording, useCameraSource } from './source.js';
import { CameraSettings, openSettings, settingsTitle } from './Settings.jsx';

export function Icon({ size: s }) {
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, background: 'linear-gradient(160deg, #3a3f47, #15171b)',
      boxShadow: `0 ${s * 0.04}px ${s * 0.12}px rgba(0,0,0,0.35)`, overflow: 'hidden', alignItems: 'center', justifyContent: 'center' }}>
      {/* camera body with a large lens */}
      <View style={{ position: 'absolute', left: s * 0.16, top: s * 0.3, width: s * 0.68, height: s * 0.46, borderRadius: s * 0.08, backgroundColor: '#d9dde3' }} />
      <View style={{ position: 'absolute', left: s * 0.24, top: s * 0.23, width: s * 0.18, height: s * 0.09, borderRadius: s * 0.03, backgroundColor: '#d9dde3' }} />
      <View style={{ position: 'absolute', left: s * 0.32, top: s * 0.33, width: s * 0.36, height: s * 0.36, borderRadius: s * 0.18, backgroundColor: '#23262c' }} />
      <View style={{ position: 'absolute', left: s * 0.38, top: s * 0.39, width: s * 0.24, height: s * 0.24, borderRadius: s * 0.12, background: 'linear-gradient(135deg, #5b8cff, #1d2a66)' }} />
      <View style={{ position: 'absolute', left: s * 0.44, top: s * 0.43, width: s * 0.06, height: s * 0.06, borderRadius: s * 0.03, backgroundColor: 'rgba(255,255,255,0.8)' }} />
      <View style={{ position: 'absolute', left: s * 0.72, top: s * 0.35, width: s * 0.06, height: s * 0.06, borderRadius: s * 0.03, backgroundColor: '#30d158' }} />
    </View>
  );
}

const pad = (n) => String(n).padStart(2, '0');
function stamp() {
  const d = new Date();
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}.${pad(d.getMinutes())}.${pad(d.getSeconds())}`;
}
function outDir() {
  const dir = `${userDirs().pictures}/${tr('camera.folder')}`;
  try { fs.mkdir(userDirs().pictures); } catch (e) { /* already there */ }
  try { fs.mkdir(dir); } catch (e) { /* already there */ }
  return dir;
}
function freeName(base, ext) {
  const dir = outDir();
  for (let n = 1; n < 1000; n++) {
    const p = `${dir}/${base}${n > 1 ? ` (${n})` : ''}.${ext}`;
    try { fs.stat(p); } catch (e) { return p; }
  }
  return `${dir}/${base} ${Date.now()}.${ext}`;
}

function Shot({ path, onOpen }) {
  const thumb = useThumb(path, 128);
  return (
    <View onClick={onOpen} style={{ width: 52, height: 40, borderRadius: 6, overflow: 'hidden', backgroundColor: '#2a2a2e', border: '1px solid rgba(255,255,255,0.12)' }}>
      {thumb ? <Image src={thumb} style={{ width: 52, height: 40, objectFit: 'cover' }} /> : null}
    </View>
  );
}

// Photo / Video switch, as camera apps do it: two words, the current one in yellow.
function ModeSwitch({ value, onChange }) {
  return (
    <View style={{ flexDirection: 'row', gap: 4 }}>
      {[['photo', tr('camera.photo')], ['video', tr('camera.video')]].map(([v, label]) => (
        <View key={v} onClick={() => onChange(v)} style={{ height: 24, paddingHorizontal: 10, borderRadius: 12, justifyContent: 'center',
          backgroundColor: value === v ? 'rgba(255,214,10,0.14)' : 'transparent' }}>
          <Text style={{ fontSize: 12, fontWeight: 600, color: value === v ? '#ffd60a' : 'rgba(255,255,255,0.7)', whiteSpace: 'nowrap' }}>{label}</Text>
        </View>
      ))}
    </View>
  );
}

// The empty state on the black viewfinder: a drawn camera, a title and one hint line.
function NoCamera({ title, hint }) {
  return (
    <View style={{ position: 'absolute', left: 0, right: 0, top: 0, bottom: 0, alignItems: 'center', justifyContent: 'center', gap: 8, paddingHorizontal: 32 }}>
      <View style={{ width: 52, height: 38, marginBottom: 8 }}>
        <View style={{ position: 'absolute', left: 12, top: 0, width: 16, height: 8, borderRadius: 2, backgroundColor: 'rgba(255,255,255,0.35)' }} />
        <View style={{ position: 'absolute', left: 0, top: 5, width: 52, height: 33, borderRadius: 7, backgroundColor: 'rgba(255,255,255,0.35)' }} />
        <View style={{ position: 'absolute', left: 15, top: 10, width: 22, height: 22, borderRadius: 11, backgroundColor: '#0b0b0d' }} />
        <View style={{ position: 'absolute', left: 20, top: 15, width: 12, height: 12, borderRadius: 6, backgroundColor: 'rgba(255,255,255,0.35)' }} />
      </View>
      <Text style={{ fontSize: 15, fontWeight: 600, color: '#f2f2f7', textAlign: 'center' }}>{title}</Text>
      {hint ? <Text style={{ fontSize: 12, color: 'rgba(235,235,245,0.6)', textAlign: 'center', maxWidth: 360, lineHeight: 1.4 }}>{hint}</Text> : null}
    </View>
  );
}

// (0.8.9.6.2) app skins (docs/THEMES-GUIDE.md, "App skins → the shared shapes"): a header a theme may add above the app
export default function Camera() {
  const { args } = useAppWindow();
  if (args?.settings) return <CameraSettings />;
  return <SkinHeader app="camera" title={appName(getApp('camera'))}><CameraMain /></SkinHeader>;
}

function CameraMain() {
  const { id: winId } = useAppWindow();
  const [s] = useSettings();
  const mirror = prefs(s).mirror ?? true;
  // the cameras are listed on a worker when the window opens and again when one is plugged in or out (sdk/cameras.js)
  const { cams, choice, id, denied, player: p } = useCameraSource();
  const [mode, setMode] = useState('photo');
  const [flash, setFlash] = useState(false);
  const [recStart, setRecStart] = useState(0);
  const [shots, setShots] = useState([]);
  const [now, setNow] = useState(Date.now());
  const starting = useRef(null);
  const live = useRef({ id: 0, rec: false, gone: false });
  live.current.id = id;
  live.current.rec = recStart > 0;

  useEffect(() => {
    wm.setMenus(winId, [{ label: tr('files.menu.file'), items: [{ label: tr('shell.app.settings'), hint: '❖,', onClick: openSettings }] }]);
  });
  // the camera may stay open for the settings window: a video doesn't go on without this one, its button and its clock
  useEffect(() => () => {
    live.current.gone = true;
    starting.current?.cancel?.();
    if (live.current.rec) media.cameraRecord(live.current.id, APP, null);
    setRecording(false);
  }, []);
  useEffect(() => { setRecording(recStart > 0); }, [recStart]);
  useEffect(() => { if (id) media.view(id, { mirror: mirror ? 1 : 0, fit: 'contain', background: 0xff000000 }); }, [id, mirror]);
  useEffect(() => { if (!recStart) return undefined; const tmr = setInterval(() => setNow(Date.now()), 250); return () => clearInterval(tmr); }, [recStart]);

  useEffect(() => {
    if (p.photo?.ok) { setShots((l) => [p.photo.path, ...l].slice(0, 12)); }
  }, [p.photo]);
  useEffect(() => {
    if (p.video?.ok) setShots((l) => [p.video.path, ...l].slice(0, 12));
    setRecStart(0);
  }, [p.video]);
  // the camera went (unplugged, or its helper ended) with a video being made: no "video" comes
  useEffect(() => { if (p.error || p.closed) setRecStart(0); }, [p.error, p.closed]);

  const shoot = () => {
    if (!id) return;
    if (mode === 'photo') {
      media.photo(id, freeName(tr('camera.photoName', { date: stamp() }), 'jpg'), mirror);
      setFlash(true);
      setTimeout(() => setFlash(false), 160);
      return;
    }
    if (recStart) { media.cameraRecord(id, APP, null); return; }
    // its file is being made (seconds on a disk that another program is filling): pressed again, it is called off
    if (starting.current) { starting.current.cancel?.(); return; }
    const mine = starting.current = {};
    media.cameraRecord(id, APP, freeName(tr('camera.videoName', { date: stamp() }), 'mp4'), { mic: true, mirror, source: micToUse(soundState.get(), prefs(settings.get()).mic).source,
      appName: tr('apps.camera'), started: mine })
      .then((ok) => { starting.current = null; if (!ok) return; if (live.current.gone) media.cameraRecord(id, APP, null); else setRecStart(Date.now()); });
  };
  useKeyboard((e) => {
    if (e.meta && (e.base || e.key) === ',') { openSettings(); return; }
    if (e.key === ' ' || e.key === 'Enter') shoot();
  });

  const none = !!cams && !choice.list.length;
  const recording = mode === 'video' && recStart > 0;
  return (
    <View style={{ flex: 1, backgroundColor: '#0b0b0d' }}>
      <View style={{ flex: 1 }}>
        <MediaView media={id} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0 }} />
        {(none || denied || p.error) && (
          none ? <NoCamera title={tr('camera.none')} hint={tr('camera.noneHint')} />
            : <NoCamera title={denied ? tr('camera.deniedTitle') : tr('camera.errorTitle')} hint={denied ? tr('camera.denied') : tr('camera.error', { error: errorText(p.error) })} />
        )}
        {flash && <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: 'rgba(255,255,255,0.85)' }} />}
        {recStart > 0 && (
          <View style={{ position: 'absolute', top: 12, left: 0, right: 0, alignItems: 'center' }}>
            <View style={{ flexDirection: 'row', gap: 8, alignItems: 'center', paddingHorizontal: 12, height: 26, borderRadius: 13, backgroundColor: 'rgba(0,0,0,0.6)' }}>
              <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: '#ff3b30' }} />
              <Text style={{ fontSize: 12, fontWeight: 500, color: '#fff', direction: 'ltr' }}>{mediaFormatTime(now - recStart)}</Text>
            </View>
          </View>
        )}
      </View>
      <View style={{ height: 88, flexDirection: 'row', alignItems: 'center', gap: 16, paddingHorizontal: 20, backgroundColor: '#161618' }}>
        <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: 1, backgroundColor: 'rgba(255,255,255,0.08)' }} />
        <View style={{ flex: 1, minWidth: 0, flexDirection: 'row', gap: 6, overflow: 'hidden' }}>
          {shots.slice(0, 3).map((x) => <Shot key={x} path={x} onOpen={() => wm.open(/\.mp4$/.test(x) ? 'player' : 'photos', { new: true, args: { path: x } })} />)}
        </View>
        <View onClick={shoot} style={{ width: 60, height: 60, borderRadius: 30, border: '3px solid #ffffff', alignItems: 'center', justifyContent: 'center', opacity: id ? 1 : 0.5 }}>
          <View style={{ width: recording ? 22 : 46, height: recording ? 22 : 46, borderRadius: recording ? 5 : 23,
            backgroundColor: mode === 'video' ? '#ff3b30' : '#ffffff' }} />
        </View>
        <View style={{ flex: 1, minWidth: 0, alignItems: 'flex-end', gap: 8 }}>
          <ModeSwitch value={mode} onChange={(v) => !recStart && setMode(v)} />
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, maxWidth: '100%' }}>
            <Text style={{ flexShrink: 1, minWidth: 0, fontSize: 12, color: 'rgba(235,235,245,0.7)', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{tr('camera.mirror')}</Text>
            <Toggle on={mirror} onChange={(v) => setPrefs({ mirror: v })} />
          </View>
        </View>
      </View>
      <View style={{ position: 'absolute', left: 12, right: 12, top: 12, flexDirection: 'row', alignItems: 'flex-start', gap: 8, pointerEvents: 'box-none' }}>
        <View style={{ flex: 1, minWidth: 0, flexDirection: 'row', pointerEvents: 'none' }}>
          {choice.missing && choice.now ? (
            <View style={{ flexShrink: 1, flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 12, paddingVertical: 6, borderRadius: 14, backgroundColor: 'rgba(0,0,0,0.6)' }}>
              <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: '#ff9f0a' }} />
              <Text style={{ flexShrink: 1, fontSize: 12, lineHeight: 1.35, color: '#fff', textAlign: 'start' }}>{tr('sources.goneCam', { name: choice.name, now: choice.now.label })}</Text>
            </View>
          ) : choice.now && !recStart ? (
            <View style={{ flexShrink: 1, paddingHorizontal: 10, height: 24, justifyContent: 'center', borderRadius: 12, backgroundColor: 'rgba(0,0,0,0.5)' }}>
              <Text style={{ fontSize: 11, color: '#e5e5ea', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{choice.now.label}{p.info ? ` · ${p.info.width}×${p.info.height}` : ''}</Text>
            </View>
          ) : null}
        </View>
        <View onClick={openSettings} focusable accessibilityLabel={settingsTitle()} title={settingsTitle()}
          style={{ width: 32, height: 32, borderRadius: 16, alignItems: 'center', justifyContent: 'center', backgroundColor: 'rgba(72,72,76,0.85)' }}>
          <Text style={{ fontSize: 16, color: '#fff' }}>⚙</Text>
        </View>
      </View>
    </View>
  );
}
