// commandmodel.js — the Alma command panel's closed commands (Mail roadmap stage 4, approved 2026-11-30: "Alma acting on
// the mailbox"), the pure part (server/tests/mail_alma_command_test.mjs). An order is the PERSON's text, typed in the panel;
// it is read here by fixed rules in Spanish, English and Portuguese, never by the model, and never from a message: no
// mail text ever reaches parseOrder. What it can do is a closed list, each with its tier:
//
//   on its own   read, summarize, sort into Focused / Other, flag scams, suggest replies, search (no command needed)
//   asks first   move to Trash or Junk, archive in bulk, move to a folder, mark read or unread in bulk, and (stage 6)
//                create a rule written in plain words, unsubscribe from a sender's list (COMMANDS)
//   never        send, delete forever, empty the Trash, open attachments or links, change accounts or passwords (NEVER)
//
// A command shows a confirmation card with what it found; only the person's click runs it, and the activity log keeps
// what to undo (undoOf). Anything else typed is a question for Alma's search (questionOf).
//
//   parseOrder(text, now)            { kind: 'command', verb, to?, where } | { kind: 'command', verb: 'rule', rule }
//                                    | { kind: 'command', verb: 'unsubscribe', where: { from } } | { kind: 'never', why } | { kind: 'unclear' }
//                                    | { kind: 'question', terms, since }
//   matches(items, where, now)       the list items the command applies to
//   undoOf(entry)                    the requests that put things back, or null
//   ACTIVITY_MAX, logActivity(list, entry)

import { isRuleOrder, parseRuleWords } from './rulesmodel.js';

export const COMMANDS = ['trash', 'junk', 'archive', 'move', 'read', 'unread', 'rule', 'unsubscribe'];
export const NEVER = ['send', 'forever', 'emptyTrash', 'open', 'account'];
export const TIERS = { own: ['read', 'summarize', 'sort', 'scams', 'suggest', 'search'], ask: COMMANDS, never: NEVER };
export const ACTIVITY_MAX = 100;
export const MATCH_MAX = 500;

const fold = (s) => String(s || '').toLowerCase().normalize('NFD').replace(/[̀-ͯ]/g, '');
const has = (s, alt) => new RegExp(`(?<![\\p{L}\\p{N}])(?:${alt})(?![\\p{L}\\p{N}])`, 'u').test(s);

const NEVER_RULES = [
  ['emptyTrash', '(empty|vaciar|vacia|vacie|esvaziar|esvazie|esvazia)\\s+(the\\s+|la\\s+|a\\s+)?(trash|bin|papelera|lixeira|lixo)'],
  ['forever', 'forever|permanently|permanent|para siempre|definitivamente|permanentemente|de verdad|sin papelera|sem lixeira'],
  ['send', 'send|reply|answer|forward|envia|enviar|envie|manda|mandar|responde|responder|contesta|contestar|reenvia|reenviar|encaminha|encaminhar'],
  ['open', 'open|abri|abrir|abre|download|descarga|descargar|baixa|baixar|click|clic|clica|clicar'],
  ['account', 'password|contrasena|clave|senha|account|cuenta|conta|signature|firma|assinatura|settings|ajustes|configuracion|configuracoes'],
];
const VERBS = [
  ['unread', '(mark|marca|marcar|marque)\\b.*\\b(unread|no leidos?|sin leer|nao lidas?|nao lidos?)'],
  ['read', '(mark|marca|marcar|marque)\\b.*\\b(read|leidos?|leidas?|lidas?|lidos?)'],
  ['junk', '(move|mueve|mover|mova|manda|send|pasa|pasar)\\b.*\\b(to|a|al|para|como)\\s+(the\\s+|o\\s+)?(junk|spam|no deseado|correo no deseado|lixo eletronico)|(mark|marca|marcar|marque)\\b.*\\b(as\\s+|como\\s+)?(spam|junk|no deseado)'],
  ['archive', 'archive|archiva|archivar|archive|arquiva|arquivar|arquive'],
  ['trash', 'delete|remove|trash|borra|borrar|borre|elimina|eliminar|elimine|tira|tirar|apaga|apagar|apague|exclui|excluir|exclua|deleta|deletar'],
  ['move', '(move|mueve|mover|mova|pasa|pasar)'],
];

// "older than 7 days", "de más de 7 días", "com mais de 7 dias", "anteriores a 30 días", "older than a week"
function olderDays(s) {
  const m = /(?:older than|more than|over|de mas de|mas de|mas antiguos? que|anteriores? a|com mais de|mais de|mais antig[oa]s? que|antes de)\s+(\d{1,4}|un|una|a|one|uma|um)\s+(day|days|dia|dias|week|weeks|semana|semanas|month|months|mes|meses)/.exec(s);
  if (!m) return 0;
  const n = /^\d/.test(m[1]) ? Number(m[1]) : 1;
  const unit = m[2];
  return n * (/^(week|semana)/.test(unit) ? 7 : /^(month|mes)/.test(unit) ? 30 : 1);
}

// "from ana@x.com", "de Mercado Libre", "do Banco" — up to the next keyword or the end
function fromOf(raw, s) {
  const m = /(?:^|\s)(?:from|de|del|do|da|dos|das|remitente|sender)\s+([^,;]+?)(?=\s+(?:older|de mas|mas de|com mais|anteriores|that|que|to|a la|al|a|para|as|como)\b|[,;]|\.(?:\s|$)|$)/.exec(s);
  if (!m) return '';
  let who = m[1].trim();
  // the words that name a folder or a kind of mail aren't a sender
  if (has(who, 'spam|junk|no deseado|newsletters?|boletines|promociones|inbox|bandeja|entrada|hoy|today|hoje|semanas?|weeks?|dias?|days?|mes|meses|months?') || /^\d/.test(who)) return '';
  who = who.replace(/^(the|el|la|los|las|o|a|os|as)\s+/, '');
  return who.length >= 2 && who.length <= 80 ? who : '';
}

// "unsubscribe from X", "desuscribime de X", "darme de baja de X", "cancelar la suscripción de X", "descadastrar de X"
const UNSUB = '(unsubscribe|desuscribi(?:me|rme)|desuscribir|desuscribete|darme de baja|dame de baja|dar de baja|cancela(?:r)? (?:la |mi )?suscripcion|cancelar (?:a |minha )?inscricao|descadastra(?:r|r-me|-me)?|sair da lista)';

export function parseOrder(text, now = Date.now()) {
  const raw = String(text || '').trim().slice(0, 300);
  if (!raw) return { kind: 'unclear' };
  const s = fold(raw).replace(/\s+/g, ' ');
  // (stage 6) unsubscribing: the sender's list (one sender, by its name or address); never "send" or "open" on its own
  if (has(s, UNSUB)) {
    const m = new RegExp(`${UNSUB}\\s+(?:from|de|del|da|do|dos|das|a|al)?\\s*(?:the\\s+|la\\s+|el\\s+|los\\s+|las\\s+|o\\s+|a\\s+)?(?:newsletter\\s+(?:de|of|from)\\s+|boletin\\s+de\\s+|lista\\s+de\\s+)?(.+)$`, 'u').exec(s);
    const who = m ? m[m.length - 1].trim().replace(/[.!?]+$/, '').replace(/\s+(newsletters?|boletin(?:es)?|boletim|emails?|correos?|mails?|list|lista)$/, '').trim() : '';
    return who.length >= 2 && who.length <= 80 ? { kind: 'command', verb: 'unsubscribe', where: { folder: 'inbox', filter: 'all', olderDays: 0, today: false, from: who } } : { kind: 'unclear' };
  }
  // (stage 6) a rule written in plain words: read by fixed rules (rulesmodel.js); the card shows it before it is saved
  if (isRuleOrder(raw)) {
    if (has(s, 'send|reply|answer|forward|responde|responder|contesta|contestar|reenvia|reenviar|encaminha|encaminhar|forever|para siempre|permanentemente')) return { kind: 'never', why: has(s, 'forever|para siempre|permanentemente') ? 'forever' : 'send' };
    const r = parseRuleWords(raw);
    return r.rule ? { kind: 'command', verb: 'rule', rule: r.rule } : { kind: 'unclear', why: r.error };
  }
  const verb = (VERBS.find(([, re]) => new RegExp(re, 'u').test(s)) || [])[0];
  // the "never" list first: an order that also asks for one of those isn't run at all
  for (const [why, re] of NEVER_RULES) {
    if (!has(s, re)) continue;
    // emptying the Trash and deleting forever are never done; "send", "reply", "open" without one of the commands
    // are refused (with one, "send the newsletters to spam" is a move); an account or a password with a command too
    if (why === 'emptyTrash' || why === 'forever' || ((why === 'send' || why === 'open') && !verb) || (why === 'account' && (verb || has(s, 'change|cambia|cambiar|cambie|muda|mudar|mude|altera|alterar|altere|reset|edit|editar|edita|set')))) return { kind: 'never', why };
  }
  if (!verb) {
    const terms = s.replace(/[^\p{L}\p{N}@.\s-]/gu, ' ').split(/\s+/).filter((w) => w.length > 2 && !STOP.has(w)).slice(0, 8);
    return terms.length ? { kind: 'question', terms, since: sinceOf(s, now) } : { kind: 'unclear' };
  }
  const where = { folder: has(s, 'spam|junk|no deseado|correo no deseado|lixo eletronico|lixo') && verb !== 'junk' ? 'junk' : 'inbox', filter: 'all', olderDays: olderDays(s), today: has(s, 'today|hoy|hoje'), from: fromOf(raw, s) };
  if (has(s, 'newsletters?|boletin|boletines|promociones|promos?|publicidad|marketing|ofertas|promocoes')) where.filter = 'other';
  if (has(s, 'unread|no leidos?|sin leer|nao lidas?|nao lidos?') && verb !== 'unread') where.filter = where.filter === 'other' ? 'other' : 'unread';
  if (verb === 'move') {
    const m = /(?:to|a|al|para)\s+(?:the\s+|la\s+|el\s+|a\s+|o\s+)?(?:folder\s+|carpeta\s+|pasta\s+)?["“]?([^"”]{1,60})["”]?$/.exec(raw.trim());
    if (!m) return { kind: 'unclear' };
    return { kind: 'command', verb, to: m[1].trim(), where };
  }
  const all = has(s, 'all|every|todos?|todas?|tudo|everything');
  if (!all && where.folder === 'inbox' && where.filter === 'all' && !where.olderDays && !where.today && !where.from) return { kind: 'unclear' };
  return { kind: 'command', verb, where };
}

const STOP = new Set(('the and for with this that are was what how much many when where who did does have has from about ' +
  'que los las del por para con una como cuanto cuanta cuantos cuando donde quien fue esta este pague pago mis ' +
  'uma uns umas dos das pelo pela quanto quanta quando onde quem foi esse essa paguei meu minha').split(' '));

function sinceOf(s, now) {
  const d = new Date(now);
  if (has(s, 'this year|este ano|este año|neste ano|desde enero|since january')) return new Date(d.getFullYear(), 0, 1).getTime();
  if (has(s, 'this month|este mes|este mês|neste mes')) return new Date(d.getFullYear(), d.getMonth(), 1).getTime();
  if (has(s, 'this week|esta semana|nesta semana')) return now - 7 * 864e5;
  return 0;
}

export function matches(items, where, now = Date.now()) {
  const sod = new Date(now); sod.setHours(0, 0, 0, 0);
  const who = fold(where?.from || '');
  return (items || []).filter((it) => {
    if (!it || typeof it.uid !== 'number') return false;
    if (where.olderDays && !(Number(it.date) < now - where.olderDays * 864e5)) return false;
    if (where.today && !(Number(it.date) >= sod.getTime())) return false;
    if (where.filter === 'unread' && it.seen) return false;
    if (who && !(fold(it.from).includes(who) || fold(it.email).includes(who))) return false;
    return true;
  }).slice(0, MATCH_MAX);
}

// An activity entry: { at, verb, to?, groups: [{ acct, from, to?, uids, keys: [{ date, email, subject }] }], undone? }
export function logActivity(list, entry) {
  return [entry, ...(Array.isArray(list) ? list : [])].slice(0, ACTIVITY_MAX);
}

// What puts it back: flags are reversed; a move is undone by finding the messages in the folder they went to (by date,
// sender and subject: a move gives them new numbers) and moving them back. null: nothing to undo.
export function undoOf(entry) {
  if (!entry || entry.undone) return null;
  // (stage 6) a rule Alma saved is taken out again; an unsubscribe can't be taken back (the list's server has it)
  if (entry.verb === 'rule') return entry.ruleId ? [{ op: 'rule-remove', id: entry.ruleId }] : null;
  if (entry.verb === 'unsubscribe') return null;
  if (!Array.isArray(entry.groups)) return null;
  // (labels) what Alma labelled: the label comes off again
  if (entry.verb === 'label') {
    const slot = entry.slot;
    if (!Number.isInteger(slot) || slot < 1 || slot > 38) return null;
    return entry.groups.map((g) => ({ op: 'flag', args: { acct: g.acct, folder: g.from, uids: g.uids, remove: [`label${slot}`] } }));
  }
  if (entry.verb === 'read' || entry.verb === 'unread') {
    return entry.groups.map((g) => ({ op: 'flag', args: { acct: g.acct, folder: g.from, uids: g.uids, ...(entry.verb === 'read' ? { remove: ['seen'] } : { add: ['seen'] }) } }));
  }
  return entry.groups.filter((g) => g.to).map((g) => ({ op: 'find-move', acct: g.acct, folder: g.to, back: g.from, keys: g.keys }));
}

// the items of a folder that are the moved ones (same date, sender and subject)
export function findMoved(items, keys) {
  const want = new Set((keys || []).map((k) => `${k.date}|${fold(k.email)}|${fold(k.subject)}`));
  return (items || []).filter((it) => want.has(`${it.date}|${fold(it.email)}|${fold(it.subject)}`));
}

// ---- dates and times found in a message (offered for Calendar or Tasks, never added by themselves) ----
const MONTHS = {
  jan: 0, january: 0, enero: 0, ene: 0, janeiro: 0, feb: 1, february: 1, febrero: 1, fevereiro: 1, fev: 1, mar: 2, march: 2, marzo: 2, marco: 2,
  apr: 3, april: 3, abril: 3, abr: 3, may: 4, mayo: 4, maio: 4, jun: 5, june: 5, junio: 5, junho: 5, jul: 6, july: 6, julio: 6, julho: 6,
  aug: 7, august: 7, agosto: 7, ago: 7, sep: 8, sept: 8, september: 8, septiembre: 8, setiembre: 8, setembro: 8, set: 8,
  oct: 9, october: 9, octubre: 9, outubro: 9, out: 9, nov: 10, november: 10, noviembre: 10, novembro: 10,
  dec: 11, december: 11, diciembre: 11, dic: 11, dezembro: 11, dez: 11,
};
const WEEKDAYS = { sunday: 0, domingo: 0, monday: 1, lunes: 1, segunda: 1, tuesday: 2, martes: 2, terca: 2, wednesday: 3, miercoles: 3, quarta: 3,
  thursday: 4, jueves: 4, quinta: 4, friday: 5, viernes: 5, sexta: 5, saturday: 6, sabado: 6 };

function timeOf(s) {
  const m = /(?:at|a las|a la|as|às|alle)\s+(\d{1,2})(?:[:.h](\d{2}))?\s*(am|pm|hs|h)?|(\d{1,2}):(\d{2})\s*(am|pm|hs|h)?|(\d{1,2})\s*(am|pm)/.exec(s);
  if (!m) return null;
  let h = Number(m[1] ?? m[4] ?? m[7]), min = Number(m[2] ?? m[5] ?? 0) || 0;
  const ap = m[3] || m[6] || m[8];
  if (ap === 'pm' && h < 12) h += 12;
  if (ap === 'am' && h === 12) h = 0;
  return h <= 23 && min <= 59 ? { h, min } : null;
}

// { start (ms), allDay, phrase } of the first date the text names, or null. ref: the message's date.
export function findWhen(text, ref = Date.now()) {
  const s = fold(text).slice(0, 4000);
  const base = new Date(ref);
  let day = null;
  let phrase = '';
  let m = /(\d{4})-(\d{2})-(\d{2})/.exec(s);
  if (m) { day = new Date(Number(m[1]), Number(m[2]) - 1, Number(m[3])); phrase = m[0]; }
  if (!day && (m = /(?<!\d)(\d{1,2})\/(\d{1,2})(?:\/(\d{2,4}))?(?!\d)/.exec(s))) {
    const y = m[3] ? (m[3].length === 2 ? 2000 + Number(m[3]) : Number(m[3])) : base.getFullYear();
    const a = Number(m[1]), b = Number(m[2]);
    // day/month in most of LordOS's languages; month/day only when the first can't be a day of that month
    const [d, mo] = b > 12 && a <= 12 ? [b, a] : [a, b];
    if (mo >= 1 && mo <= 12 && d >= 1 && d <= 31) { day = new Date(y, mo - 1, d); phrase = m[0]; }
  }
  if (!day && (m = /(?<![\p{L}\d])(\d{1,2})(?:st|nd|rd|th)?\s+(?:de\s+)?([a-z]{3,10})(?:\s+(?:de\s+)?(\d{4}))?/u.exec(s)) && MONTHS[m[2]] !== undefined) {
    day = new Date(m[3] ? Number(m[3]) : base.getFullYear(), MONTHS[m[2]], Number(m[1])); phrase = m[0];
  }
  if (!day && (m = /(?<![\p{L}])([a-z]{3,10})\s+(\d{1,2})(?:st|nd|rd|th)?(?:,?\s+(\d{4}))?(?![\d])/u.exec(s)) && MONTHS[m[1]] !== undefined) {
    day = new Date(m[3] ? Number(m[3]) : base.getFullYear(), MONTHS[m[1]], Number(m[2])); phrase = m[0];
  }
  if (!day && (m = /(?<![\p{L}])(tomorrow|manana|amanha|pasado manana|depois de amanha)(?![\p{L}])/u.exec(s))) {
    day = new Date(base.getFullYear(), base.getMonth(), base.getDate() + (m[1].includes('pasado') || m[1].includes('depois') ? 2 : 1)); phrase = m[0];
  }
  if (!day) {
    for (const [name, wd] of Object.entries(WEEKDAYS)) {
      const k = new RegExp(`(?<![\\p{L}])(?:(?:next|this|el|este|el proximo|proximo|na|nesta|a proxima)\\s+)?${name}(?:-feira)?(?![\\p{L}])`, 'u').exec(s);
      if (!k) continue;
      const delta = ((wd - base.getDay()) + 7) % 7 || 7;
      day = new Date(base.getFullYear(), base.getMonth(), base.getDate() + delta);
      phrase = k[0];
      break;
    }
  }
  if (!day || Number.isNaN(day.getTime())) return null;
  // a date without a year that already passed is next year's
  if (day.getTime() < new Date(base.getFullYear(), base.getMonth(), base.getDate()).getTime() - 864e5 && !/\d{4}/.test(phrase)) day.setFullYear(day.getFullYear() + 1);
  const near = s.slice(Math.max(0, s.indexOf(phrase) - 40), s.indexOf(phrase) + phrase.length + 40);
  const tm = timeOf(near);
  if (tm) day.setHours(tm.h, tm.min, 0, 0);
  return { start: day.getTime(), allDay: !tm, phrase };
}

// ---- "When they'll read it": the hour this person usually answers, from the times of their messages ----
// dates: ms of the messages they sent the person. { hour, count } of the busiest hour (local time), or null under 3.
export function usualHour(dates) {
  const n = new Array(24).fill(0);
  let total = 0;
  for (const d of dates || []) { const t = Number(d); if (!t) continue; n[new Date(t).getHours()]++; total++; }
  if (total < 3) return null;
  let best = 0;
  for (let h = 1; h < 24; h++) if (n[h] > n[best]) best = h;
  return n[best] >= 2 ? { hour: best, count: n[best], total } : null;
}
// the next time at that hour (today if still ahead, else tomorrow), ms
export function nextAt(hour, now = Date.now()) {
  const d = new Date(now); d.setMinutes(0, 0, 0); d.setHours(hour);
  if (d.getTime() <= now + 5 * 60000) d.setDate(d.getDate() + 1);
  return d.getTime();
}
