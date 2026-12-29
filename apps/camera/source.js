// source.js — which camera the Camera uses and its one open source, shared by its window and its settings window (a camera is
// opened once: the settings show the same picture). It opens with the first of the two and closes with the last.
// settings.camera: { key, keyName } the camera ('' the first there is), { mic, micName } its videos' microphone ('' the
// system's), { mirror }; { was } a /dev/videoN of an older LordOS until the first list says which camera it is (once).
import { media, usePlayer, useCameras, useStore, createStore, settings, useSettings, perms, permsRev, cameraChoice, legacyCamera, capturePatch } from '@lordos/sdk';
import { useEffect } from 'react';

export const APP = 'camera';
export const prefs = (s) => (s?.camera && typeof s.camera === 'object' ? s.camera : {});
export const setPrefs = (asked) => {
  const patch = capturePatch(prefs(settings.get()), asked, ['key', 'keyName', 'mic', 'micName']);   // (Hands) which ones are the person's
  settings.set((s) => ({ ...s, camera: { ...prefs(s), ...patch } }));
};

// id: the open source, 0 while there is none; denied: the person said no; recording: a video is being made, and the
// camera stays whatever is chosen or plugged in meanwhile
export const source = createStore({ id: 0, denied: false, recording: false });
export const setRecording = (recording) => { if (source.get().recording !== recording) source.set({ recording }); };

let refs = 0, opened = null, asked = 0;
function open(device) {
  const mine = ++asked, { id } = source.get();
  opened = device;
  if (id) { source.set({ id: 0 }); media.close(id); }
  if (!device) { source.set({ denied: false }); return; }
  media.camera(APP, device, { width: 1280, height: 720 }).then((nid) => {
    if (mine !== asked || !refs) { if (nid) media.close(nid); return; }
    source.set({ id: nid || 0, denied: !nid });
  });
}

// { cams, choice, id, denied, player }: for the two windows
export function useCameraSource() {
  const cams = useCameras();
  const [s] = useSettings();
  const c = prefs(s);
  const src = useStore(source);
  const allowed = useStore(permsRev, () => perms.get(APP, 'camera') === 'allow');
  const choice = cameraChoice(cams, c.key || '', c.keyName);
  const device = c.was ? null : choice.now?.device || null;
  useEffect(() => {
    if (!c.was) return;
    const found = legacyCamera(cams, c.was);
    if (found) settings.set((x) => { const { was, ...rest } = prefs(x); return { ...x, camera: { ...rest, ...found } }; });
  }, [cams, c.was]);
  useEffect(() => { refs++; return () => { if (--refs === 0) { open(null); source.set({ recording: false }); } }; }, []);
  useEffect(() => { if (!src.recording && (device !== opened || (src.denied && allowed))) open(device); }, [device, src.recording, allowed]);
  return { cams, choice, id: src.id, denied: src.denied, player: usePlayer(src.id) };
}
