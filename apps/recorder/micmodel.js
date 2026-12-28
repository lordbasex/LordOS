// micmodel.js — which microphone the Voice Recorder uses (pure, tested by server/tests/recorder_mic_scene.mjs). st is
// useSound()'s state; saved is settings.recorder.mic, a source's name, '' the system's (Settings → Sound).
import { VOICE_SOURCE } from '../../sdk/studiomodel.js';

const list = (x) => (Array.isArray(x) ? x : []);
export const FORMATS = ['opus', 'mp3', 'wav'];
export function recorderPrefs(raw) {
  const r = raw && typeof raw === 'object' ? raw : {};
  const str = (x) => (typeof x === 'string' ? x : '');
  return { mic: str(r.mic), micName: str(r.micName), format: FORMATS.includes(r.format) ? r.format : 'opus' };
}
export const isVoice = (m) => !!m && m.name === VOICE_SOURCE;
// a source's whole name, Noise Reduction's translated (voice)
export const micLabel = (m, voice) => (!m ? '' : isVoice(m) ? voice : m.description || m.name);
export const micsOf = (st) => list(st?.sources).filter((s) => s && s.name && s.monitorOf === -1);
// What a recording that names no source reads: the default one, whatever it is, and null while none is known. Never "the
// first of the list": that name could be another microphone's.
export const systemMic = (st) => list(st?.sources).find((s) => s && s.default) || null;
// What the next recording asks for: the saved one while it is connected, else '' (the system's). missing: it isn't there
export function micToUse(st, saved) {
  if (!saved) return { source: '', missing: false };
  if (micsOf(st).some((m) => m.name === saved)) return { source: saved, missing: false };
  return { source: '', missing: !!st?.connected };
}
// The microphone a source name stands for now
export const micNamed = (st, source) => (source && micsOf(st).find((m) => m.name === source)) || systemMic(st);
// The one a recording under way reads: its own stream says it (PipeWire moves it when its microphone is unplugged, or
// when the system's changes). app: the name that recording was started with; source: what it asked for
export function micInUse(st, app, source) {
  const mine = list(st?.outputs).filter((o) => o && o.appId === 'org.lordos.Media' && o.app === app);
  return (mine.length === 1 && list(st?.sources).find((s) => s && s.index === mine[0].source)) || micNamed(st, source);
}
