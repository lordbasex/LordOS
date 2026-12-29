// micmodel.js — what the Voice Recorder keeps in settings.recorder (pure, tested by server/tests/recorder_mic_scene.mjs).
// Which microphone that means now is every app's one rule, sdk/sourcemodel.js.
export { micLabel, systemMic, micToUse, micInUse } from '../../sdk/sourcemodel.js';

export const FORMATS = ['opus', 'mp3', 'wav'];
export function recorderPrefs(raw) {
  const r = raw && typeof raw === 'object' ? raw : {};
  const str = (x) => (typeof x === 'string' ? x : '');
  return { mic: str(r.mic), micName: str(r.micName), format: FORMATS.includes(r.format) ? r.format : 'opus' };
}
