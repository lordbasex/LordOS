// dictation.js — speaking instead of typing (docs/VOICE.md "Dictation", 0.8.9.6.4). lord.voice.dictate* opens
// lord-server's own microphone stream only between Dictate and Stop, keeps what it hears in lord-server's memory and has
// the confined lord-stt helper (Whisper) write it down piece by piece, at each pause; the app gets the text, never the audio. In an isolated system
// app the same names go over the broker (BOP_VOICE). Before the microphone opens, the app's microphone permission is
// asked with the system's prompt (privacy.js requestPermission). An AI agent never turns it on (lord-server refuses
// while one owns the input). Pure parts: dictatemodel.js.
import { createStore } from './store.js';
import { requestPermission, markDeviceUse } from './privacy.js';
import { dictateLang, dictateView, dictateErrorKey } from './dictatemodel.js';

const api = () => (typeof lord !== 'undefined' && lord.voice && typeof lord.voice.dictateStart === 'function') ? lord.voice : null;
const inApp = () => typeof lord !== 'undefined' && lord.broker && typeof lord.broker.request === 'function';

// the button's state: { phase, seconds, level, left, error } (dictatemodel.js dictateView); one dictation at a time
export const dictation = createStore(dictateView({ state: 'idle' }));

export function dictationAvailable() { try { return !!api()?.dictateAvailable(); } catch (e) { return false; } }
// the Whisper models installed (["whisper-small", …]); only the desktop's own context lists them
export function dictationModels() { try { return api()?.dictateModels ? api().dictateModels() || [] : []; } catch (e) { return []; } }

let timer = null, onText = null, owner = '';
const stopWatch = () => { clearInterval(timer); timer = null; };

// A piece that is written down is taken at once, while listening goes on (lord-server cuts the dictation at the pauses);
// the last one comes with final.
function poll() {
  const v = api();
  if (!v) return;
  let st = null;
  try { st = v.dictateState(); } catch (e) { st = { state: 'error', error: 'failed' }; }
  const view = dictateView(st);
  let final = false;
  if (view.ready || view.phase === 'done') {
    let got = null;
    try { got = v.dictateTake(); } catch (e) { got = null; }
    final = view.phase === 'done' || !!(got && got.final);
    if (onText && got && typeof got.text === 'string' && got.text) onText({ text: got.text, lang: String(got.lang || ''), final });
  }
  if (final) {
    stopWatch();
    if (!inApp() && owner) markDeviceUse(owner, 'microphone', false);
    onText = null;
    dictation.set(dictateView({ state: 'idle' }));
    return;
  }
  dictation.set({ ...view, ready: false });
  if (view.phase === 'error' || view.phase === 'idle') {
    stopWatch();
    if (!inApp() && owner) markDeviceUse(owner, 'microphone', false);
    onText = null;
  } else if (view.phase !== 'listening' && !inApp() && owner) markDeviceUse(owner, 'microphone', false);   // it stopped by itself
}

// Starts a dictation for app (the built-in app whose microphone permission counts, e.g. 'mail'); locale: the language
// spoken (the interface's by default). cb({ text, lang, final }) gets each piece as it is written down: one per pause
// while the person speaks, and the rest after Stop. Resolves to
// { ok: true } or { ok: false, key } with the message key (voice.dictate.*) to show.
export async function startDictation(app, locale, cb) {
  const v = api();
  if (!v) return { ok: false, key: 'shell.voice.dictate.noModel' };
  if (!dictationAvailable()) return { ok: false, key: 'shell.voice.dictate.noModel' };
  const allowed = await requestPermission(app, 'microphone');
  if (!allowed) return { ok: false, key: 'shell.voice.dictate.noPermission' };
  try {
    if (inApp()) v.dictateStart(dictateLang(locale));
    else v.dictateStart(app, dictateLang(locale));
  } catch (e) {
    return { ok: false, key: dictateErrorKey(e && (e.code || e.message)) };
  }
  owner = app;
  if (!inApp()) markDeviceUse(app, 'microphone', true);
  onText = cb || null;
  stopWatch();
  dictation.set(dictateView({ state: 'listening' }));
  timer = setInterval(poll, 150);
  return { ok: true };
}

// Stops listening: what was heard is written down (the result reaches startDictation's cb)
export function stopDictation() { try { api()?.dictateStop(); } catch (e) { /* nothing was listening */ } poll(); }

// Stops and drops it: nothing is written
export function cancelDictation() {
  stopWatch();
  onText = null;
  try { api()?.dictateCancel(); } catch (e) { /* nothing to cancel */ }
  if (!inApp() && owner) markDeviceUse(owner, 'microphone', false);
  dictation.set(dictateView({ state: 'idle' }));
}

export { dictateErrorKey };
