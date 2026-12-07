// dictatemodel.js — the pure parts of dictation (sdk/dictation.js; docs/VOICE.md "Dictation"), tested by
// server/tests/dictate_model_test.mjs.

// one dictation's limit (server/src/stt/dictate.h DICTATE_MAX_SECONDS)
export const DICTATE_MAX_SECONDS = 120;

// The language Whisper is asked for: the interface's (es, pt-BR → pt, zh-Hant → zh, fil → tl), or "auto" when it isn't
// one Whisper knows by that code. The same rule as sttproto.c stt_locale_lang.
export function dictateLang(locale) {
  const s = String(locale || '');
  if (s === 'fil') return 'tl';
  const m = /^([a-z]{2,3})(?:[-_]|$)/.exec(s);
  return m ? m[1] : 'auto';
}

// What the button shows for a dictation state from lord.voice.dictateState():
//   idle | listening | transcribing | done | error | busy (another window or app is dictating) | unavailable
// ready: a piece is written down and waits to be taken; working: a piece is being written down while listening goes on
export function dictateView(st, available = true) {
  if (!available) return { phase: 'unavailable', seconds: 0, level: 0, left: DICTATE_MAX_SECONDS, ready: false, working: false };
  const s = st && typeof st === 'object' ? st : { state: 'idle' };
  const phase = ['idle', 'listening', 'transcribing', 'done', 'error', 'busy'].includes(s.state) ? s.state : 'idle';
  const seconds = Number.isFinite(s.seconds) && s.seconds > 0 ? s.seconds : 0;
  const max = Number.isFinite(s.max) && s.max > 0 ? s.max : DICTATE_MAX_SECONDS;
  const level = Number.isFinite(s.level) ? Math.max(0, Math.min(100, Math.round(s.level))) : 0;
  return { phase, seconds, level, left: Math.max(0, Math.ceil(max - seconds)), error: phase === 'error' ? String(s.error || '') : '',
    ready: s.ready === true, working: s.working === true && phase !== 'idle' };
}

// m:ss for the button's timer
export const dictateClock = (seconds) => {
  const s = Math.max(0, Math.floor(Number(seconds) || 0));
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
};

// The text Whisper heard, put into what is written at the caret: a space before it unless the caret follows a space,
// a line start or an opening bracket/quote; a space after it unless what follows starts with a space or punctuation;
// its first letter capitalised when it starts a sentence (the text before ends with . ! ? or is empty). Returns
// { text, caret } with the new caret after the inserted words.
export function insertDictation(before, after, heard) {
  const b = String(before || ''), a = String(after || '');
  let h = String(heard || '').replace(/\s+/g, ' ').trim();
  if (!h) return { text: b + a, caret: b.length };
  const prev = b.replace(/[ \t]+$/, '');
  const sentenceStart = !prev.trim() || /[.!?¡¿…\n]\s*$/.test(b) || /[.!?…]$/.test(prev);
  if (sentenceStart) h = h.charAt(0).toLocaleUpperCase() + h.slice(1);
  const needLead = b.length > 0 && !/[\s(\[{"'«“¿¡]$/.test(b);
  const needTrail = a.length > 0 && !/^[\s.,;:!?…)\]}"'»”]/.test(a);
  const ins = (needLead ? ' ' : '') + h + (needTrail ? ' ' : '');
  return { text: b + ins + a, caret: b.length + ins.length - (needTrail ? 1 : 0) };
}

// errors.json codes a failed dictation may carry (lord-server's) → the message key to show; anything else: failed
export const DICTATE_ERRORS = {
  'media.denied.microphone': 'shell.voice.dictate.noPermission', 'hands.refused': 'shell.voice.dictate.hands', 'voice.dictateNoModel': 'shell.voice.dictate.noModel',
  'voice.dictateBusy': 'shell.voice.dictate.busy', 'voice.dictateRestricted': 'shell.voice.dictate.restricted', 'rec.noMicrophone': 'shell.voice.dictate.noMicrophone',
  restricted: 'shell.voice.dictate.restricted', microphone: 'shell.voice.dictate.noMicrophone', 'no-model': 'shell.voice.dictate.noModel', 'no-helper': 'shell.voice.dictate.noModel',
  timeout: 'shell.voice.dictate.timeout',
};
export const dictateErrorKey = (code) => DICTATE_ERRORS[String(code || '')] || 'shell.voice.dictate.failed';
