// toolsmodel.js — the rules of Mail's stage 7 tools (docs/MAIL.md "Beyond the classic client"), pure and tested
// (server/tests/mail_tools_model_test.mjs). The file itself is tools.json in Mail's data folder (tools.js).
//
//   normalizeTools(raw)              a complete, valid object (junk → the defaults); every list bounded
//   normEmail(s)                     the address as compared: trimmed, lower case; '' when it isn't one
//   addAddr(list, email) / dropAddr  a set of addresses, at most MAX_ADDRS (the oldest go first)
//   isReceipt(m)                     a message that looks like an invoice or a receipt (subject, sender)
//   arrivalAction(tools, m)          what to do with a new inbox message: 'block' | 'screen' | 'receipt' | null
//   snoozePresets(now)               { later, tomorrow, weekend, nextWeek } as ms
//   dueSnoozes(tools, now)           the snoozed messages whose time came
//   QUICK_ACTIONS, quickStepOk(s)    the closed set of quick-step actions
//   paletteMatch(items, q)           the command palette's filter: every word of q in the label, best first

export const MAX_ADDRS = 5000;
export const MAX_SNOOZED = 2000;
export const MAX_LATER = 500;
export const MAX_STEPS = 30;
export const QUICK_ACTIONS = ['read', 'unread', 'flag', 'task', 'archive', 'move', 'junk'];

export const TOOLS_DEFAULTS = Object.freeze({
  v: 1,
  screener: false,      // first messages from unknown senders wait in "To Approve"
  approved: [],         // addresses let through the screener
  blocked: [],          // addresses turned down: their mail goes to Junk
  receipts: false,      // invoices and receipts go to their own folder and skip the inbox
  vip: [],              // VIP senders: always notified, a mark on their rows
  snoozed: [],          // [{ acct, folder, uid, subject, from, until }] (moved to "Snoozed" until then)
  later: [],            // Reply later: [{ acct, folder, uid, subject, from, date }]
  steps: [],            // quick steps: [{ id, name, actions: [{ do, folder? }] }]
  folders: {},          // the folders made for them, per account: { [acct]: { screen, receipts, snoozed } } (named in the
                        // person's language when made, then kept)
});

const str = (v, max = 300) => (typeof v === 'string' ? v.slice(0, max) : '');
const num = (v) => (Number.isFinite(v) ? v : 0);

export function normEmail(s) {
  const e = typeof s === 'string' ? s.trim().toLowerCase() : '';
  return e.length <= 254 && /^[^\s@<>"(),;:]+@[^\s@<>"(),;:]+$/.test(e) ? e : '';
}

const addrList = (v) => {
  const seen = new Set();
  for (const x of Array.isArray(v) ? v : []) { const e = normEmail(x); if (e) seen.add(e); }
  return [...seen].slice(-MAX_ADDRS);
};

const ref = (x) => (x && typeof x === 'object' && typeof x.acct === 'string' && typeof x.folder === 'string' && Number.isInteger(x.uid) && x.uid > 0
  ? { acct: str(x.acct, 40), folder: str(x.folder, 500), uid: x.uid, subject: str(x.subject), from: str(x.from, 200) } : null);

export function quickStepOk(s) {
  return !!(s && typeof s === 'object' && typeof s.name === 'string' && s.name.trim() && Array.isArray(s.actions) && s.actions.length &&
    s.actions.length <= 6 && s.actions.every((a) => a && QUICK_ACTIONS.includes(a.do) && (a.do !== 'move' || (typeof a.folder === 'string' && a.folder))));
}

export function normalizeTools(raw) {
  const r = raw && typeof raw === 'object' && !Array.isArray(raw) ? raw : {};
  return {
    v: 1,
    screener: r.screener === true,
    approved: addrList(r.approved),
    blocked: addrList(r.blocked),
    receipts: r.receipts === true,
    vip: addrList(r.vip),
    snoozed: (Array.isArray(r.snoozed) ? r.snoozed : []).map((x) => { const b = ref(x); return b && num(x.until) > 0 ? { ...b, until: x.until } : null; })
      .filter(Boolean).slice(-MAX_SNOOZED),
    later: (Array.isArray(r.later) ? r.later : []).map((x) => { const b = ref(x); return b ? { ...b, date: num(x.date) } : null; }).filter(Boolean).slice(-MAX_LATER),
    steps: (Array.isArray(r.steps) ? r.steps : []).filter(quickStepOk).slice(0, MAX_STEPS)
      .map((s, i) => ({ id: str(s.id, 40) || `s${i + 1}`, name: str(s.name.trim(), 60), actions: s.actions.map((a) => (a.do === 'move' ? { do: 'move', folder: str(a.folder, 500) } : { do: a.do })) })),
    folders: Object.fromEntries(Object.entries(r.folders && typeof r.folders === 'object' ? r.folders : {}).slice(0, 64)
      .filter(([k, v]) => typeof k === 'string' && k.length <= 40 && v && typeof v === 'object')
      .map(([k, v]) => [k, Object.fromEntries(['screen', 'receipts', 'snoozed'].filter((n) => typeof v[n] === 'string' && v[n]).map((n) => [n, str(v[n], 200)]))])),
  };
}

export function addAddr(list, email) {
  const e = normEmail(email);
  if (!e) return list;
  return [...list.filter((x) => x !== e), e].slice(-MAX_ADDRS);
}
export const dropAddr = (list, email) => { const e = normEmail(email); return list.filter((x) => x !== e); };
export const hasAddr = (list, email) => { const e = normEmail(email); return !!e && list.includes(e); };

// invoices and receipts: the words of the subject in the languages LordOS's people write most, or a billing sender
const RECEIPT_SUBJECT = /\b(receipt|invoice|your order|order confirm\w*|payment (received|confirm\w*)|factura|recibo|comprobante|boleta|tu (compra|pedido)|su (compra|pedido)|fatura|nota fiscal|seu pedido|sua compra|rechnung|quittung|facture|reçu|ricevuta|fattura|faktura|kwitansi|struk)\b/i;
const RECEIPT_SENDER = /^(billing|invoice|invoices|receipts?|payments?|facturacion|facturación|faturamento|factura|facturas|rechnung)[@.+_-]/i;

export function isReceipt(m) {
  if (!m) return false;
  return RECEIPT_SUBJECT.test(String(m.subject || '')) || RECEIPT_SENDER.test(normEmail(m.email));
}

// a new message in an inbox: blocked senders go to Junk, unknown ones to the screener, receipts to their folder
export function arrivalAction(tools, m) {
  const e = normEmail(m?.email);
  if (!e) return null;
  if (tools.blocked.includes(e)) return 'block';
  if (tools.vip.includes(e)) return null;
  if (tools.screener && !tools.approved.includes(e)) return 'screen';
  if (tools.receipts && isReceipt(m)) return 'receipt';
  return null;
}

export function snoozePresets(now) {
  const d = new Date(now);
  const at = (days, h) => { const x = new Date(d); x.setDate(x.getDate() + days); x.setHours(h, 0, 0, 0); return x.getTime(); };
  const later = now + 3 * 3600 * 1000;
  const toSat = (6 - d.getDay() + 7) % 7 || 7;
  const toMon = (1 - d.getDay() + 7) % 7 || 7;
  return { later, tomorrow: at(1, 8), weekend: at(toSat, 9), nextWeek: at(toMon, 8) };
}

export const dueSnoozes = (tools, now) => tools.snoozed.filter((s) => s.until <= now);

export function paletteMatch(items, q) {
  const words = String(q || '').toLocaleLowerCase().split(/\s+/).filter(Boolean);
  if (!words.length) return items.slice(0, 50);
  const scored = [];
  for (const it of items) {
    const l = String(it.label || '').toLocaleLowerCase();
    if (!words.every((w) => l.includes(w))) continue;
    scored.push([l.startsWith(words[0]) ? 0 : l.includes(` ${words[0]}`) ? 1 : 2, it]);
  }
  return scored.sort((a, b) => a[0] - b[0]).map((x) => x[1]).slice(0, 50);
}

// Mail stage 7, meeting prep: the text Lumo's summary reads — the meeting, the recent mail with its people and only the
// file excerpts the person ticked in the session's sheet (name and excerpt; Mail never has their paths). Plain data (llm/writing.c fences it); every part bounded.
export function prepText(event, mails, hits) {
  const cut = (s, n) => String(s || '').replace(/[\u0000-\u001f]+/g, ' ').slice(0, n);
  const lines = [`Meeting: ${cut(event?.title, 200)}`];
  for (const m of (Array.isArray(mails) ? mails : []).slice(0, 12)) lines.push(`Mail: ${cut(m.from || m.email, 120)} — ${cut(m.subject, 200)} — ${cut(m.preview, 300)}`);
  for (const h of (Array.isArray(hits) ? hits : []).slice(0, 30)) lines.push(`File ${cut(h.name, 300)}: ${cut(h.excerpt, 300)}`);
  return lines.join('\n').slice(0, 12000);
}
