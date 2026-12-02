// almamodel.js — Alma in Mail (Mail roadmap stage 4), the pure part (server/tests/mail_alma_model_test.mjs). What Alma is
// sent and how its answer is read. The model runs on this computer (writing.c's fixed actions, through the broker in the
// isolated Mail); a message's text is always data in those requests, and what comes back is only ever shown as text or
// put in a draft the person edits: nothing here turns an answer into an action on the mailbox.
//
//   ALMA_MAX                       characters one request may carry (the engine's context, writingmodel WRITE_MAX_CHARS)
//   ownText(text)                  a message's own words: no quoted lines, quote headers or signature
//   messageText(msg)               the subject and the own words of a message, capped
//   threadText(msgs)               a conversation, oldest first, each with its sender, capped (the newest kept)
//   inboxLines(items, since)       today's messages as "sender | subject | start" lines for "inbox", capped
//   bullets(text)                  the points of a summary, as plain strings (at most 8)
//   replyOptions(text)             the three short replies of "replies", as plain strings
//   detectLang(text)               the language of a text, one of the interface languages, or ''
//   chunks(text, max)              a long text in pieces of at most max characters, cut between paragraphs
//   needsTranslation(text, ui)     the message's language when it isn't the reader's and Alma can translate it, else ''
//   ownCopies(map, id, entry)      the person's own-language copies of sent replies, at most OWN_MAX (the oldest go)
//   findOwnCopy(map, msg)          a sent message's own copy (same account, subject, first recipient, within ten minutes)
//   normalizeAlma(raw)             alma.json, valid

export const ALMA_MAX = 4000;
export const OWN_MAX = 300;
export const LANGS = ['ar', 'az', 'bg', 'bn', 'ca', 'de', 'el', 'en', 'es', 'fa', 'fi', 'fil', 'fr', 'hi', 'hu', 'id', 'it', 'ja',
  'ko', 'lt', 'ms', 'nl', 'pl', 'pt', 'ro', 'ru', 'sv', 'sw', 'th', 'tr', 'uk', 'ur', 'vi', 'zh-Hans', 'zh-Hant'];

const ctl = /[\u0000-\u0008\u000b\u000c\u000e-\u001f\u007f]/g;
const cap = (s, n) => { const a = [...s]; return a.length > n ? a.slice(0, n).join('') : s; };
const capEnd = (s, n) => { const a = [...s]; return a.length > n ? a.slice(a.length - n).join('') : s; };

// "On Mon, 3 Nov 2026 at 10:00, Ana <ana@x> wrote:", "El lun, 3 nov … escribió:", "Em … escreveu:", "Le … a écrit :"
const QUOTE_HEAD = /^\s*(on|el|em|le|am|il|op)\b.{0,200}(wrote|escribió|escreveu|a écrit|schrieb|ha scritto|schreef)\s*:\s*$/i;
const FWD_HEAD = /^\s*-{2,}\s*(forwarded message|mensaje reenviado|mensagem encaminhada|original message|mensaje original)\s*-{2,}/i;

export function ownText(text) {
  const lines = String(text || '').replace(/\r\n?/g, '\n').replace(ctl, '').split('\n');
  const out = [];
  for (const l of lines) {
    if (/^-- ?$/.test(l)) break;                     // the signature separator
    if (QUOTE_HEAD.test(l) || FWD_HEAD.test(l)) break;
    if (/^\s*>/.test(l)) continue;                   // a quoted line
    out.push(l);
  }
  return out.join('\n').replace(/\n{3,}/g, '\n\n').trim();
}

export function messageText(msg) {
  const subj = String(msg?.subject || '').replace(ctl, '').trim();
  const body = ownText(msg?.text) || String(msg?.text || '').replace(ctl, '').trim();
  return cap(subj ? `${subj}\n\n${body}` : body, ALMA_MAX).trim();
}

// msgs: [{ from: [{ name, email }] | from: string, date, text }] oldest first
export function threadText(msgs) {
  const parts = (msgs || []).map((m) => {
    const f = Array.isArray(m?.from) ? (m.from[0]?.name || m.from[0]?.email || '') : String(m?.from || m?.email || '');
    const body = ownText(m?.text || m?.preview || '');
    return body ? `${f.replace(ctl, '').trim() || '?'}:\n${cap(body, 1500)}` : '';
  }).filter(Boolean);
  return capEnd(parts.join('\n\n---\n\n'), ALMA_MAX).trim();
}

const oneLine = (s, n) => cap(String(s || '').replace(ctl, ' ').replace(/[|\n]+/g, ' ').replace(/\s+/g, ' ').trim(), n);

export function inboxLines(items, since = 0) {
  const rows = [];
  let n = 0;
  for (const it of items || []) {
    if (!it || (since && Number(it.date) < since)) continue;
    const line = `${oneLine(it.from || it.email, 60) || '?'} | ${oneLine(it.subject, 120)} | ${oneLine(it.preview, 160)}`;
    if (n + line.length + 1 > ALMA_MAX) break;
    rows.push(line);
    n += line.length + 1;
    if (rows.length >= 40) break;
  }
  return rows.join('\n');
}

export function bullets(text, max = 8) {
  const out = [];
  for (const raw of String(text || '').split('\n')) {
    const l = raw.replace(/^\s*(?:[-•*·–]|\d{1,2}[.)])\s+/, '').replace(ctl, '').trim();
    if (!l) continue;
    out.push(cap(l, 400));
    if (out.length >= max) break;
  }
  return out;
}

export function replyOptions(text) {
  return bullets(text, 3).map((s) => s.replace(/^["“«]|["”»]$/g, '').trim()).filter(Boolean);
}

// ---- the language of a text ----
// Scripts first (each writes only a few of LordOS's languages), then, in Latin script, the most common words.
const SCRIPT = [
  [/[฀-๿]/g, 'th'], [/[가-힯]/g, 'ko'], [/[぀-ヿ]/g, 'ja'], [/[ঀ-৿]/g, 'bn'],
  [/[ऀ-ॿ]/g, 'hi'], [/[Ͱ-Ͽ]/g, 'el'],
];
const WORDS = {
  en: 'the and you that is for with this are have your not be will of to it we can',
  es: 'que el los las de y en por para con una es no se lo del su al muy pero gracias',
  pt: 'que não de para com uma os as do da em você é por mais se no na obrigado também',
  fr: 'le les et des est que pour vous pas une dans sur avec ce qui je nous merci',
  it: 'il che di non per una sono della con ma questo come gli è anche grazie',
  de: 'der die und das ist nicht sie ich mit für ein eine den auf zu wir danke',
  nl: 'de het een en van is niet dat je ik voor met op zijn te we bedankt',
  pl: 'nie się jest że na to do jak co ale tak dla czy po jestem dziękuję',
  ro: 'și este nu că la pe cu pentru un mai sunt care vă mulțumesc',
  tr: 've bir bu için ile da de ne çok değil ama gibi daha teşekkürler',
  id: 'dan yang di ini itu untuk dengan tidak ada saya kami akan dari bisa kamu saja',
  ms: 'dan yang di ini itu untuk dengan tidak ada saya kami akan dari boleh awak sahaja tak',
  fil: 'ang ng mga sa na at ay ko mo ako hindi po salamat',
  sv: 'och att det som är en på för med inte jag har vi tack',
  fi: 'ja on ei se että mutta kun ole olen tämä minä kiitos',
  hu: 'és az hogy nem egy is van de meg ez köszönöm',
  lt: 'ir kad yra ne su tai į kaip bet aš ačiū',
  az: 'və bir bu üçün ilə də ki deyil amma mən təşəkkür',
  ca: 'que el els les de i en per amb una és no del molt gràcies',
  sw: 'na ya wa kwa ni la za katika hii kwamba asante',
  vi: 'và của là không có những được cho người này một',
};
const SETS = Object.fromEntries(Object.entries(WORDS).map(([k, v]) => [k, new Set(v.split(' '))]));
const HANT = /[這個們來說為時會國對與還麼樣當應過]/g;
const HANS = /[这个们来说为时会国对与还么样当应过]/g;

// whole words only (JavaScript's \\b knows no accented letters)
const hits = (s, alt) => (s.match(new RegExp(`(?<!\\p{L})(?:${alt})(?!\\p{L})`, 'giu')) || []).length;

export function detectLang(text) {
  const s = String(text || '').slice(0, 3000);
  if (!s.trim()) return '';
  const letters = (s.match(/\p{L}/gu) || []).length || 1;
  for (const [re, code] of SCRIPT) if ((s.match(re) || []).length / letters > 0.2) return code;
  const arabic = (s.match(/[؀-ۿ]/g) || []).length;
  if (arabic / letters > 0.3) {
    if (/[ٹڈڑںے]/.test(s)) return 'ur';
    if (/[پچژگکی]/.test(s) && !/[ىة]/.test(s)) return 'fa';
    return 'ar';
  }
  const cyr = (s.match(/[Ѐ-ӿ]/g) || []).length;
  if (cyr / letters > 0.3) {
    if (/[іїєґ]/i.test(s)) return 'uk';
    if (/[ыэё]/i.test(s)) return 'ru';
    return (s.match(/ъ/g) || []).length > 1 ? 'bg' : 'ru';
  }
  const han = (s.match(/[一-鿿]/g) || []).length;
  if (han / letters > 0.3) return (s.match(HANT) || []).length > (s.match(HANS) || []).length ? 'zh-Hant' : 'zh-Hans';
  if (/[ơưđ]/i.test(s) && (s.match(/[ạảấầẩẫậắằẳẵặẹẻẽếềểễệỉịọỏốồổỗộớờởỡợụủứừửữựỳỵỷỹ]/gi) || []).length > 2) return 'vi';
  const words = s.toLowerCase().match(/\p{L}+/gu) || [];
  const score = {};
  for (const w of words) for (const k in SETS) if (SETS[k].has(w)) score[k] = (score[k] || 0) + 1;
  const ranked = Object.entries(score).sort((a, b) => b[1] - a[1]);
  if (!ranked.length || ranked[0][1] < 2) return '';
  let best = ranked[0][0];
  // Indonesian and Malay share most short words: the one whose own words appear
  if (best === 'id' || best === 'ms') best = hits(s, 'boleh|awak|sahaja|tak|kerana') ? 'ms' : 'id';
  // Spanish and Portuguese (and Catalan) share "que", "de": their own words decide
  if (best === 'es' || best === 'pt' || best === 'ca') {
    const pt = hits(s, 'não|você|também|obrigad[oa]|são|então|\\p{L}+ção|\\p{L}+ões');
    const es = hits(s, 'también|gracias|usted|pero|muy|hola|\\p{L}+ción') + (s.match(/[ñ¿¡]/gi) || []).length;
    const ca = hits(s, 'els|amb|és|molt|gràcies|perquè');
    best = ca > es && ca > pt ? 'ca' : pt > es ? 'pt' : es > pt ? 'es' : best;
  }
  return best;
}

export function chunks(text, max = ALMA_MAX) {
  const out = [];
  let cur = '';
  for (const para of String(text || '').split(/\n{2,}/)) {
    const p = para.trim();
    if (!p) continue;
    const pieces = [...p].length > max ? (p.match(new RegExp(`[\\s\\S]{1,${max}}`, 'gu')) || []) : [p];
    for (const q of pieces) {
      if (cur && [...cur].length + [...q].length + 2 > max) { out.push(cur); cur = ''; }
      cur = cur ? `${cur}\n\n${q}` : q;
    }
  }
  if (cur) out.push(cur);
  return out;
}

export const baseLang = (code) => {
  const c = String(code || '');
  if (LANGS.includes(c)) return c;
  if (/^zh[-_](hant|tw|hk|mo)/i.test(c)) return 'zh-Hant';
  if (/^zh/i.test(c)) return 'zh-Hans';
  const b = c.split(/[-_]/)[0].toLowerCase();
  return LANGS.includes(b) ? b : '';
};

export function needsTranslation(text, ui) {
  const l = detectLang(text);
  const u = baseLang(ui);
  return l && u && l !== u && LANGS.includes(l) ? l : '';
}

// map: { [id]: { lang, text, at, acct, subject, to } }; the newest OWN_MAX kept
export function ownCopies(map, id, entry) {
  const m = { ...(map && typeof map === 'object' ? map : {}) };
  if (!id || typeof id !== 'string' || id.length > 300) return m;
  if (entry) {
    m[id] = { lang: String(entry.lang || '').slice(0, 10), text: cap(String(entry.text || ''), 20000), at: Number(entry.at) || 0,
      acct: String(entry.acct || '').slice(0, 100), subject: cap(String(entry.subject || ''), 300), to: String(entry.to || '').toLowerCase().slice(0, 300) };
  }
  else delete m[id];
  const keys = Object.keys(m).sort((a, b) => (m[b].at || 0) - (m[a].at || 0));
  for (const k of keys.slice(OWN_MAX)) delete m[k];
  return m;
}

// ---- Alma's own file (alma.json in Mail's data folder): display and writing choices, the own copies ----
export const READ_MODES = ['auto', 'offer', 'off'];
export function normalizeAlma(raw) {
  const r = raw && typeof raw === 'object' ? raw : {};
  return {
    v: 1,
    translateRead: READ_MODES.includes(r.translateRead) ? r.translateRead : 'auto',   // a mail in another language
    replyInTheirs: r.replyInTheirs !== false,                                          // offer to send in the sender's
    smartReplies: r.smartReplies !== false,
    own: ownCopies(r.own, '', null),
    // Focused / Other as the person taught it (Move to Focused / Other on a message): sender addresses, newest first
    focusYes: emailList(r.focusYes), focusNo: emailList(r.focusNo),
    // the command panel's log (commandmodel.js logActivity): what Alma did, with what undoes it
    activity: (Array.isArray(r.activity) ? r.activity : []).filter((e) => e && typeof e === 'object' && typeof e.verb === 'string').slice(0, 100),
  };
}

export const FOCUS_LEARN_MAX = 2000;
const emailOk = (e) => typeof e === 'string' && e.length < 255 && /^[^\s@]+@[^\s@]+$/.test(e);
function emailList(l) {
  const out = [];
  for (const e of Array.isArray(l) ? l : []) {
    const x = String(e || '').trim().toLowerCase();
    if (emailOk(x) && !out.includes(x)) out.push(x);
    if (out.length >= FOCUS_LEARN_MAX) break;
  }
  return out;
}
// the person moved a sender's mail to Focused (yes) or Other: it goes into that list and out of the other
export function teachFocus(p, email, focused) {
  const x = String(email || '').trim().toLowerCase();
  if (!emailOk(x)) return p;
  const yes = (p.focusYes || []).filter((e) => e !== x), no = (p.focusNo || []).filter((e) => e !== x);
  return focused ? { ...p, focusYes: emailList([x, ...yes]), focusNo: no } : { ...p, focusYes: yes, focusNo: emailList([x, ...no]) };
}

// The own copy of a sent message: same account, subject and first recipient, sent within ten minutes of it
const normSubj = (s) => String(s || '').replace(/^\s*((re|fwd?|rv|tr|aw|sv)\s*:\s*)+/i, '').trim().toLowerCase();
export function findOwnCopy(map, msg) {
  if (!map || !msg) return null;
  const to = String(msg.to?.[0]?.email || '').toLowerCase(), subj = normSubj(msg.subject), at = Number(msg.date) || 0;
  let best = null;
  for (const e of Object.values(map)) {
    if (!e || String(e.acct) !== String(msg.acct) || e.to !== to || normSubj(e.subject) !== subj) continue;
    const d = Math.abs((e.at || 0) - at);
    if (d <= 600000 && (!best || d < best.d)) best = { d, e };
  }
  return best ? best.e : null;
}

// The person's own words in a draft: from the start to the quoted original (its header line) or the signature, the
// trailing blank lines left out. [start, end] in the string's own units (the editor's textNow()), or null when empty.
export function ownRange(text, quoteHead, sigStart = -1) {
  const s = String(text || '');
  let end = s.length;
  const q = quoteHead ? s.indexOf(quoteHead) : -1;
  if (q >= 0) end = Math.min(end, q);
  if (sigStart >= 0) end = Math.min(end, sigStart);
  const head = s.slice(0, end);
  const lead = head.length - head.trimStart().length;
  end = head.trimEnd().length;
  return end > lead ? [lead, end] : null;
}
