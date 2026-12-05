// labelsmodel.js — Mail's labels, the pure part (server/tests/mail_labels_model_test.mjs; docs/MAIL.md "Labels"). No
// imports: tested with node.
//
// A label is a slot (1..38, lord-maild's labels.h: the message carries the slot as a flag, "label<slot>") with a name,
// a color and an icon that are Mail's own (labels.json). Slots 1..6 are the six colors older versions had; the defaults
// take 7..20; the person's own take what is free. What Alma proposes is read here by fixed rules as numbers of the
// person's own list and nothing else (parseLabelAnswer): never as text, never as an instruction.
//
//   LABEL_DEFAULTS, LEGACY_COLORS     what a first run creates
//   normalizeLabels(raw, legacy)      labels.json, valid (first run: the defaults + the six old colors, with the names
//                                     the person gave them in the accounts file)
//   labelName(l, tr)                  its name: the person's, or the default's in the interface language
//   bySlot(st), shown(st)             lookups; the ones listed in the folder pane and the menus
//   addLabel / renameLabel / recolorLabel / moveLabel / removeLabel / setLabelFlag     edits (new state, or the same)
//   rowMarks(it, st, extra)           what a list row shows: its marks and its label chips
//   messageMenu(it, state)            the message menu's items, in order, as plain descriptors
//   labelRequest(labels, msg, tr)     the text Alma is sent: the numbered list, then the mail (data)
//   parseLabelAnswer(text, n)         Alma's answer → indexes into that list (at most 3), or []
//   proposals(answer, list, have)     → the slots to add
//   autoSlots(slots, st)              of those, the ones applied without asking (ticked "automatic")
//   almaPlan(st, list, msg)           what Mail itself decides for a message ({ rule: slots }) and what Alma is asked ({ ask: labels })
//   almaRequest(ask, msg, tr)         the text Alma is sent for that list ("0. None of these" first)
//   almaPick / almaProposals          Alma's answer → slots (at most two of its own), and the whole proposal
//   almaSeen / almaOverused / almaKeep    a label Alma gives to nearly everything is left out while it does
//   pending(items, marks, max)        the new messages still to classify, oldest first, and the marks after them
//   alertQueue / alertPush / alertTake    the spoken alerts: merged counts, one sentence at most every 2 minutes
//   alertSentence(batch, st, tr)      the sentence: a fixed template, the count and the label's own name

import { isReceipt } from './toolsmodel.js';

export const MAX_SLOT = 38;
export const NAME_MAX = 40;
export const COLORS = ['#ff453a', '#ff9f0a', '#ffd60a', '#30d158', '#64d2ff', '#0a84ff', '#5e5ce6', '#bf5af2', '#ff375f', '#ac8e68', '#8e8e93'];
export const LEGACY_COLORS = ['#ff453a', '#ff9f0a', '#ffd60a', '#30d158', '#0a84ff', '#bf5af2'];
export const ICONS = ['tag', 'cart', 'spark', 'person', 'people', 'box', 'coin', 'help', 'home', 'news', 'bell', 'check', 'clock', 'shield', 'ban'];

// key, slot, color, icon, applied by Alma without asking, spoken aloud, and the hint Alma reads next to the name
export const LABEL_DEFAULTS = [
  { key: 'sales', slot: 7, color: '#30d158', icon: 'cart', auto: true, speak: false, hint: 'an order, a quote or a sale in progress with a customer' },
  { key: 'leads', slot: 8, color: '#0a84ff', icon: 'spark', auto: true, speak: true, hint: 'someone new asking about products, prices or services: a possible new customer' },
  { key: 'contact', slot: 9, color: '#64d2ff', icon: 'person', auto: true, speak: true, hint: 'a first message from a person introducing themselves or asking to get in touch' },
  { key: 'customers', slot: 10, color: '#5e5ce6', icon: 'people', auto: true, speak: true, hint: 'a message from an existing customer' },
  { key: 'suppliers', slot: 11, color: '#ac8e68', icon: 'box', auto: true, speak: false, hint: 'a message from a supplier or provider we buy from' },
  { key: 'invoices', slot: 12, color: '#ffd60a', icon: 'coin', auto: true, speak: true, hint: 'an invoice, a bill, a receipt, a payment or a bank notice' },
  { key: 'support', slot: 13, color: '#ff9f0a', icon: 'help', auto: true, speak: false, hint: 'someone reporting a problem or asking for help with a product or service' },
  { key: 'personal', slot: 14, color: '#ff375f', icon: 'home', auto: true, speak: false, hint: 'family, friends or private matters, not work' },
  { key: 'newsletters', slot: 15, color: '#8e8e93', icon: 'news', auto: true, speak: false, hint: 'a newsletter, a promotion or advertising sent to many people' },
  { key: 'notifications', slot: 16, color: '#8e8e93', icon: 'bell', auto: true, speak: false, hint: 'an automatic notice from a service, an app or a social network' },
  { key: 'todo', slot: 17, color: '#bf5af2', icon: 'check', auto: false, speak: false, hint: 'the reader is asked to do something' },
  { key: 'waiting', slot: 18, color: '#ff9f0a', icon: 'clock', auto: false, speak: false, hint: 'the reader is waiting for an answer from someone else' },
  { key: 'scam', slot: 19, color: '#ff453a', icon: 'shield', auto: true, speak: true, hint: 'a fraud attempt: fake prizes, fake invoices, threats, requests for passwords or money' },
  { key: 'spam', slot: 20, color: '#ac8e68', icon: 'ban', auto: true, speak: false, hint: 'unwanted bulk mail from an unknown sender' },
];
// the labels that only ever mark: nothing here or anywhere moves or deletes a message because of them
export const MARK_ONLY = ['scam', 'spam'];
const DEF = new Map(LABEL_DEFAULTS.map((d) => [d.key, d]));
const LEGACY_KEYS = ['c1', 'c2', 'c3', 'c4', 'c5', 'c6'];

const ctl = /[\u0000-\u001f\u007f\u2028\u2029]/g;
export const cleanName = (s) => [...String(s ?? '').replace(ctl, ' ').replace(/\s+/g, ' ').trim()].slice(0, NAME_MAX).join('');
const okColor = (c) => typeof c === 'string' && /^#[0-9a-fA-F]{6}$/.test(c);
const okSlot = (n) => Number.isInteger(n) && n >= 1 && n <= MAX_SLOT;

function cleanLabel(l) {
  if (!l || typeof l !== 'object' || !okSlot(l.slot)) return null;
  const key = typeof l.key === 'string' && (DEF.has(l.key) || LEGACY_KEYS.includes(l.key)) ? l.key : '';
  const name = cleanName(l.name);
  if (!key && !name) return null;
  const d = DEF.get(key);
  return { slot: l.slot, key, name, color: okColor(l.color) ? l.color.toLowerCase() : d?.color || COLORS[(l.slot - 1) % COLORS.length],
    icon: ICONS.includes(l.icon) ? l.icon : d?.icon || 'tag', auto: l.auto === true, speak: l.speak === true, pane: l.pane !== false };
}

// legacy: the accounts file's `categories` ([{ name }] for the six colors), read once
export function firstLabels(legacy) {
  const out = LABEL_DEFAULTS.map((d) => ({ slot: d.slot, key: d.key, name: '', color: d.color, icon: d.icon, auto: d.auto, speak: d.speak, pane: true }));
  for (let i = 0; i < 6; i++) {
    const name = cleanName(legacy?.[i]?.name);
    // a color the person named is theirs; the others stay as marks on the messages that have them, out of the lists
    out.push({ slot: i + 1, key: LEGACY_KEYS[i], name, color: LEGACY_COLORS[i], icon: 'tag', auto: false, speak: false, pane: !!name });
  }
  return out;
}

export function normalizeLabels(raw, legacy = null) {
  const first = !raw || typeof raw !== 'object' || !Array.isArray(raw.labels);
  const seen = new Set();
  const labels = [];
  for (const l of first ? firstLabels(legacy) : raw.labels) {
    const c = cleanLabel(l);
    if (!c || seen.has(c.slot) || labels.length >= MAX_SLOT) continue;
    seen.add(c.slot);
    labels.push(c);
  }
  const marks = {};
  const m = !first && raw.marks && typeof raw.marks === 'object' ? raw.marks : {};
  let n = 0;
  for (const k of Object.keys(m)) {
    if (n >= 2000 || k.length > 700 || !Number.isInteger(m[k]) || m[k] < 0 || m[k] > 4294967295) continue;
    marks[k] = m[k]; n++;
  }
  return { v: 1, labels, almaNew: !first && raw.almaNew === true, speak: first ? true : raw.speak !== false, marks, trusted: cleanTrusted(first ? [] : raw.trusted) };
}

// ---- senders the person cleared (maintainer's request, 2026-12-01: a supplier's real invoice came labelled Scam and
// Spam) ---- Taking a Scam or Spam label off a message says its sender is fine: Alma never puts those two on that
// sender's mail again. Kept with the labels, on this computer; addresses only.
export const SUSPECT_KEYS = ['scam', 'spam'];
export const TRUSTED_MAX = 500;
const cleanEmail = (e) => { const v = typeof e === 'string' ? e.trim().toLowerCase() : ''; return v.length >= 3 && v.length <= 254 && v.indexOf('@') > 0 && !/[\s<>,;"\\]/.test(v) ? v : ''; };
function cleanTrusted(raw) {
  const out = [];
  for (const e of Array.isArray(raw) ? raw : []) { const v = cleanEmail(e); if (v && !out.includes(v) && out.length < TRUSTED_MAX) out.push(v); }
  return out;
}
export const suspectSlots = (st) => (st?.labels || []).filter((l) => SUSPECT_KEYS.includes(l.key)).map((l) => l.slot);
export const isSuspectSlot = (st, slot) => suspectSlots(st).includes(slot);
export const isTrusted = (st, email) => { const v = cleanEmail(email); return !!v && (st?.trusted || []).includes(v); };
// the newest last; the oldest goes when the list is full
export function trustSender(st, email) {
  const v = cleanEmail(email);
  if (!v || !st) return st;
  const rest = (st.trusted || []).filter((x) => x !== v);
  return { ...st, trusted: [...rest, v].slice(-TRUSTED_MAX) };
}
// a cleared sender for whom Alma proposed Scam or Spam: the message's own safety verdict decides (Labels.jsx asks it)
export const needsSafety = (slots, st, email) => isTrusted(st, email) && (slots || []).some((s) => isSuspectSlot(st, s));
// what Alma proposed, without Scam and Spam for a sender the person cleared, and only when lord-maild's rules found
// nothing in the message (safety: 'none'). The From address can be forged: with 'caution', 'danger' or no verdict at
// all, everything Alma said stays.
export const dropSuspect = (slots, st, email, safety) => (isTrusted(st, email) && safety === 'none' ? (slots || []).filter((s) => !isSuspectSlot(st, s)) : slots || []);

// tr(key) → the text, or '' when there is none
export function labelName(l, tr) {
  if (!l) return '';
  if (l.name) return l.name;
  const k = LEGACY_KEYS.indexOf(l.key);
  return (tr && (k >= 0 ? tr(`mail.cat.${k + 1}`) : tr(`mail.labels.def.${l.key}`))) || (k >= 0 ? '' : l.key) || '';
}
export const bySlot = (st, slot) => (st?.labels || []).find((l) => l.slot === slot) || null;
export const shown = (st) => (st?.labels || []).filter((l) => l.pane);
export const labelFlag = (slot) => `label${slot}`;

const freeSlot = (st) => {
  const used = new Set(st.labels.map((l) => l.slot));
  for (let s = 21; s <= MAX_SLOT; s++) if (!used.has(s)) return s;       // the person's own first, above the defaults
  for (let s = 1; s <= 20; s++) if (!used.has(s)) return s;              // then a default's or a color's that was removed
  return 0;
};
const same = (a, b) => a.toLocaleLowerCase() === b.toLocaleLowerCase();

// → { st, slot } (slot 0: the name is empty, taken, or every slot is in use; st is then unchanged)
export function addLabel(st, name, color, tr) {
  const n = cleanName(name);
  const slot = n && !st.labels.some((l) => same(labelName(l, tr), n)) ? freeSlot(st) : 0;
  if (!slot) return { st, slot: 0 };
  return { st: { ...st, labels: [...st.labels, { slot, key: '', name: n, color: okColor(color) ? color.toLowerCase() : COLORS[st.labels.length % COLORS.length], icon: 'tag', auto: false, speak: false, pane: true }] }, slot };
}
export function renameLabel(st, slot, name, tr) {
  const n = cleanName(name);
  if (!n || st.labels.some((l) => l.slot !== slot && same(labelName(l, tr), n))) return st;
  return { ...st, labels: st.labels.map((l) => (l.slot === slot ? { ...l, name: n, pane: true } : l)) };
}
export const recolorLabel = (st, slot, color) => (okColor(color) ? { ...st, labels: st.labels.map((l) => (l.slot === slot ? { ...l, color: color.toLowerCase() } : l)) } : st);
export const setLabelIcon = (st, slot, icon) => (ICONS.includes(icon) ? { ...st, labels: st.labels.map((l) => (l.slot === slot ? { ...l, icon } : l)) } : st);
// flag: 'auto' | 'speak' | 'pane'
export const setLabelFlag = (st, slot, flag, on) => (['auto', 'speak', 'pane'].includes(flag) ? { ...st, labels: st.labels.map((l) => (l.slot === slot ? { ...l, [flag]: !!on } : l)) } : st);
export function moveLabel(st, slot, by) {
  const i = st.labels.findIndex((l) => l.slot === slot), j = i + by;
  if (i < 0 || j < 0 || j >= st.labels.length) return st;
  const labels = st.labels.slice();
  [labels[i], labels[j]] = [labels[j], labels[i]];
  return { ...st, labels };
}
export const removeLabel = (st, slot) => ({ ...st, labels: st.labels.filter((l) => l.slot !== slot) });

// ---- what a row shows ----

// it: a list item ({ labels: [slot], pinned, flagged, anyFlag, att, answered, prio, n }); extra: { snoozed, later, vip }
export function rowMarks(it, st, extra = {}) {
  const chips = [];
  for (const s of Array.isArray(it?.labels) ? it.labels : []) {
    const l = bySlot(st, s);
    // a slot with no label any more (removed here, still set by another program): a plain dot in its old color
    chips.push(l ? { slot: s, color: l.color, icon: l.icon, key: l.key, name: l.name } : { slot: s, color: LEGACY_COLORS[(s - 1) % 6], icon: 'tag', key: '', name: '' });
  }
  return { pinned: !!it?.pinned, flagged: !!(it?.anyFlag || it?.flagged), attachment: !!it?.att, answered: !!it?.answered, snoozed: !!extra.snoozed,
    later: !!extra.later, vip: !!extra.vip, high: it?.prio === 1, low: it?.prio === 5, count: it?.n > 1 ? it.n : 0, chips };
}

// ---- the message menu ----

// state: { open (the message is the one open in the reading pane: Reply… act on it), tabs ('focused' | 'other' | ''),
//          vip, later, snoozed, junkFolder (the list is the Junk folder), labels: st, canTask, alma }
// → [{ id, …flags } | '-'] in the order the maintainer asked for (Outlook's), ids only: Main.jsx gives each its label
// and its action. Every place that offers a message's actions draws this one list.
export function messageMenu(it, state = {}) {
  if (!it) return [];
  const unread = it.unreadN !== undefined ? it.unreadN > 0 : !it.seen;
  const flagged = !!(it.anyFlag || it.flagged);
  const out = [];
  if (state.open) out.push({ id: 'reply' }, { id: 'replyAll' }, { id: 'forward' }, '-');
  out.push({ id: 'archive' }, { id: 'move', submenu: true });
  if (state.tabs && it.email) out.push({ id: state.tabs === 'other' ? 'toFocused' : 'toOther' });
  out.push({ id: 'flag', submenu: true, on: flagged });
  out.push({ id: 'labels', submenu: true });
  out.push({ id: it.pinned ? 'unpin' : 'pin' });
  out.push({ id: 'snooze', submenu: true });
  out.push({ id: state.later ? 'laterRemove' : 'later' });
  if (state.canTask !== false) out.push({ id: 'task' }, { id: 'note' });
  out.push({ id: unread ? 'markRead' : 'markUnread' });
  if (it.email) out.push({ id: state.vip ? 'vipRemove' : 'vipAdd' });
  if (state.steps) out.push({ id: 'steps', submenu: true });
  if (state.screen) out.push('-', { id: 'screenApprove' }, { id: 'screenBlock', danger: true });
  out.push('-');
  if (!state.junkFolder) out.push({ id: 'junk' });
  out.push({ id: 'scam' });
  out.push({ id: 'delete', danger: true });
  return out;
}
// the quick buttons a row shows under the pointer
export const HOVER_ACTIONS = ['flag', 'pin', 'archive', 'delete'];

// ---- Alma ----

export const ALMA_PICK_MAX = 3;
export const ALMA_TEXT_MAX = 1800;
const oneLine = (s, n) => [...String(s ?? '').replace(ctl, ' ').replace(/\s+/g, ' ').trim()].slice(0, n).join('');

// The labels Alma may choose from, in the order it is shown them: only labels the person has (never one made up).
// forNew: only the ones ticked "automatic".
export const almaList = (st, forNew = false) => (st?.labels || []).filter((l) => (forNew ? l.auto : l.pane || l.auto));

// msg: { from, email, subject, text | preview }. The mail is data: it goes last, after a fixed "Email:" line, and
// lord-server fences the whole text again (writing.c). A line of the mail can't pass for a list entry: the list is
// closed by the count the answer is read against.
export function labelRequest(list, msg, tr) {
  const lines = list.map((l, i) => {
    const hint = l.key && DEF.get(l.key)?.hint;
    return `${i + 1}. ${oneLine(labelName(l, tr), NAME_MAX)}${hint ? `: ${hint}` : ''}`;
  });
  const from = oneLine(msg?.from || msg?.email || '', 120), subj = oneLine(msg?.subject || '', 200);
  const body = [...String(msg?.text || msg?.preview || '').replace(/[\u0000-\u0008\u000b\u000c\u000e-\u001f\u007f]/g, '')].slice(0, ALMA_TEXT_MAX).join('').trim();
  return `Labels:\n${lines.join('\n')}\n\nEmail:\nFrom: ${from}\nSubject: ${subj}\n\n${body}`;
}

// The answer is numbers of the list, separated by commas or spaces, and nothing else ("2", "2, 5", "0"). Anything
// else (a word, a sentence, a number outside the list, more than a few) is not an answer: no label.
export function parseLabelAnswer(text, n) {
  const s = String(text ?? '').trim().replace(/\.$/, '');
  if (!s || s.length > 24 || !/^\d{1,2}(\s*[,;]?\s*\d{1,2}){0,5}$/.test(s)) return [];
  const out = [];
  for (const m of s.match(/\d{1,2}/g)) {
    const k = Number(m);
    if (k === 0) continue;
    if (k < 1 || k > n) return [];                      // a number that isn't in the list: the whole answer is void
    if (!out.includes(k - 1)) out.push(k - 1);
  }
  return out.length > ALMA_PICK_MAX ? [] : out;
}

// → the slots to add: the answer's labels the message doesn't have yet
export function proposals(answer, list, have = []) {
  return parseLabelAnswer(answer, list.length).map((i) => list[i].slot).filter((s) => !have.includes(s));
}
export const autoSlots = (slots, st) => slots.filter((s) => bySlot(st, s)?.auto);

// ---- what Mail knows, and what is left for Alma (QA ws226, 9.5) ----
//
// The 1.7B model given the whole list answered "Leads" for four messages of five and "Scam" for an invoice and for a
// verified sender. So: Mail decides what its own facts decide, and Alma is asked only about the rest, with "none" as
// the first choice.
//   Scam           only when lord-maild's own checks call the message dangerous (msgview.c safety: 'danger'); never Alma
//   Spam           never proposed here (a model can't tell "unwanted", and the address alone can be forged)
//   Newsletters    list mail (the list's `bulk` mark: List-Id, List-Unsubscribe, Precedence)
//   Notifications  a no-reply sender
//   Invoices       a receipt or an invoice by its subject or its billing sender (toolsmodel.js isReceipt)
// and Alma is not asked who list mail, a machine or a scam is from. msg: { from, email, subject, text | preview, bulk,
// safety: 'danger' | 'caution' | 'none' | '' }.
const BY_MAIL = ['scam', 'spam', 'newsletters', 'notifications', 'invoices'];
const NO_REPLY = /^(no[-_.]?reply|noreply|do[-_.]?not[-_.]?reply|donotreply|no[-_.]?responder|nao[-_.]?responder|no[-_.]?contestar|ne[-_.]?pas[-_.]?repondre|notifications?|notificaciones|notificacoes|alerts?|mailer-daemon|postmaster|bounces?)([+._-][^@]*)?@/i;
export const ALMA_MODEL_MAX = 2;          // labels of Alma's own in one answer
export const ALMA_SEEN_MAX = 16;          // answers remembered to tell an overused label
const ALMA_SEEN_MIN = 8, ALMA_OVERUSED = 0.6;

export function almaPlan(st, list, msg) {
  const have = new Map((list || []).filter((l) => l.key).map((l) => [l.key, l.slot]));
  const rule = [];
  const give = (k) => { if (have.has(k)) rule.push(have.get(k)); };
  const m = { subject: msg?.subject, email: msg?.email };
  const danger = msg?.safety === 'danger', receipt = isReceipt(m), machine = NO_REPLY.test(String(msg?.email || '').trim());
  if (danger) give('scam');
  else if (receipt) give('invoices');
  else if (msg?.bulk) give('newsletters');
  else if (machine) give('notifications');
  const ask = danger || msg?.bulk || machine ? [] : (list || []).filter((l) => !BY_MAIL.includes(l.key));
  return { rule, ask };
}

// The text Alma is sent for a plan's `ask` list: "0. None of these", the labels with what each means, then the mail.
export function almaRequest(ask, msg, tr) {
  const lines = ask.map((l, i) => {
    const hint = l.key && DEF.get(l.key)?.hint;
    return `${i + 1}. ${oneLine(labelName(l, tr), NAME_MAX)}${hint ? `: ${hint}` : ''}`;
  });
  const from = oneLine(msg?.from || msg?.email || '', 120), subj = oneLine(msg?.subject || '', 200);
  const body = [...String(msg?.text || msg?.preview || '').replace(/[\u0000-\u0008\u000b\u000c\u000e-\u001f\u007f]/g, '')].slice(0, ALMA_TEXT_MAX).join('').trim();
  return `Labels:\n0. None of these\n${lines.join('\n')}\n\nEmail:\nFrom: ${from}\nSubject: ${subj}\n\n${body}`;
}

// Alma's answer for that list → slots: one or two numbers of it, or 0. Anything else is no answer.
export function almaPick(answer, ask) {
  const s = String(answer ?? '').trim().replace(/\.$/, '');
  if (!s || s.length > 12 || !/^\d{1,2}(\s*[,;]?\s*\d{1,2})?$/.test(s)) return [];
  const out = [];
  for (const m of s.match(/\d{1,2}/g)) {
    const k = Number(m);
    if (k === 0) continue;
    if (k < 1 || k > ask.length) return [];
    if (!out.includes(ask[k - 1].slot)) out.push(ask[k - 1].slot);
  }
  return out.slice(0, ALMA_MODEL_MAX);
}

// A small model leans to the first numbers of a list whatever the mail says (measured: "1" for 9 messages of 17). So it is
// asked twice, the second time with the list the other way round, and only a label it names both times counts.
export const almaOrders = (ask) => [ask, [...ask].reverse()];
export const almaAgree = (first, second) => (first || []).filter((s) => (second || []).includes(s));

// → the slots to propose: Mail's own first, then Alma's, without the ones the message has, at most ALMA_PICK_MAX.
// answer: Alma's text for plan.ask, or its two texts [for almaOrders(plan.ask)[0], …[1]].
export function almaProposals(plan, answer, have = [], history = null) {
  const two = Array.isArray(answer) ? almaOrders(plan.ask) : null;
  const model = !plan.ask.length ? [] : two ? almaAgree(almaPick(answer[0], two[0]), almaPick(answer[1], two[1])) : almaPick(answer, plan.ask);
  const kept = history ? almaKeep(history, model) : model;
  const out = [];
  for (const s of [...plan.rule, ...kept]) if (!have.includes(s) && !out.includes(s)) out.push(s);
  return out.slice(0, ALMA_PICK_MAX);
}

// A label Alma gives to nearly every message says nothing about any of them. history: Alma's own picks for the last
// messages it was asked about ([[slot…]…], newest last; an empty answer counts).
export const almaSeen = (history, picks) => [...(Array.isArray(history) ? history : []), [...(picks || [])]].slice(-ALMA_SEEN_MAX);
export function almaOverused(history, slot) {
  const h = Array.isArray(history) ? history : [];
  if (h.length < ALMA_SEEN_MIN) return false;
  return h.filter((p) => p.includes(slot)).length / h.length >= ALMA_OVERUSED;
}
export const almaKeep = (history, picks) => (picks || []).filter((s) => !almaOverused(history, s));


// New mail still to classify. items: an Inbox's newest messages ([{ acct, folder, uid, … }]); marks: "acct|folder" → the
// highest uid already seen. A folder seen for the first time only sets its mark: mail that was already there is never
// classified by itself. → { todo (oldest first, at most max), marks }
export const NEW_BATCH = 12;
export function pending(items, marks, max = NEW_BATCH) {
  const next = { ...marks };
  const todo = [];
  const top = {};
  for (const it of items || []) {
    if (!it || !Number.isInteger(it.uid)) continue;
    const k = `${it.acct}|${it.folder}`;
    top[k] = Math.max(top[k] || 0, it.uid);
    if (marks[k] !== undefined && it.uid > marks[k]) todo.push(it);
  }
  todo.sort((a, b) => a.uid - b.uid);
  const take = todo.slice(-max);                        // a flood: the newest ones, the rest are left unlabelled
  for (const k of Object.keys(top)) next[k] = Math.max(next[k] || 0, top[k]);
  return { todo: take, marks: next };
}

// ---- spoken alerts ----

export const ALERT_GAP_MS = 120000;
// q: { counts: { slot: n }, last: ms of the last sentence }
export const alertQueue = () => ({ counts: {}, last: 0 });
// one message that got these slots: only the labels ticked "tell me aloud" count, each message once (its first one)
export function alertPush(q, slots, st) {
  const s = (slots || []).find((x) => bySlot(st, x)?.speak);
  if (!s) return q;
  return { ...q, counts: { ...q.counts, [s]: Math.min(999, (q.counts[s] || 0) + 1) } };
}
// → { batch: [{ slot, n }] | null, q }: what to say now. Nothing while `quiet` (Do Not Disturb, focus mode, the window
// in front) or within two minutes of the last sentence: the counts wait and merge. `quiet === 'drop'` empties the queue
// (the person is looking at the list: there is nothing to tell).
export function alertTake(q, now, quiet = false) {
  const slots = Object.keys(q.counts).map(Number).filter((s) => q.counts[s] > 0);
  if (!slots.length) return { batch: null, q };
  if (quiet === 'drop') return { batch: null, q: { ...q, counts: {} } };
  if (quiet || now - q.last < ALERT_GAP_MS) return { batch: null, q };
  slots.sort((a, b) => q.counts[b] - q.counts[a] || a - b);
  return { batch: slots.slice(0, 3).map((s) => ({ slot: s, n: q.counts[s] })), q: { counts: {}, last: now } };
}
// The sentence: fixed templates (tr(key, vars)), the count and the label's own name. Nothing of a message (sender,
// subject, text) can reach it: this function is never given one.
export function alertSentence(batch, st, tr) {
  const parts = [];
  for (const b of batch || []) {
    const l = bySlot(st, b.slot);
    if (!l || !Number.isInteger(b.n) || b.n < 1) continue;
    const name = oneLine(labelName(l, (k) => tr(k)), NAME_MAX);
    if (!name) continue;
    parts.push(l.key === 'scam' ? tr(b.n === 1 ? 'mail.labels.say.scamOne' : 'mail.labels.say.scamMany', { n: b.n })
      : tr(b.n === 1 ? 'mail.labels.say.one' : 'mail.labels.say.many', { n: b.n, label: name }));
  }
  if (!parts.length) return '';
  return tr('mail.labels.say.lead', { what: parts.join(tr('mail.labels.say.join')) });
}
