// draftmodel.js — a draft never loses text (docs/MAIL.md "Drafts never lose text"; server/tests/mail_draft_model_test.mjs).
// Pure: no SDK, no lord.*.
//
// A compose window saves its draft on the account's server. That alone lost text: nothing was saved for the first 30
// seconds, a save that failed (offline, the server refusing) said nothing, and closing the window did not wait for
// the save. Now the window also keeps a recovery copy on this computer (lord-maild's cache, sealed like the rest:
// recovery/<slot>, at most RECOVERY_SLOTS) a moment after the person stops typing; the server draft follows after a
// longer pause; the copy goes when the draft is on the server or the message is sent, and Mail offers what is left
// when it opens.
//
//   dueSaves(s, now)                 which saves are due: { local, server }
//   recoveryEntry(d, more)           what is kept of a compose window's state (no files: they are counted in `lost`)
//   worthKeeping(entry)              does it hold anything the person wrote?
//   pickSlot(items, mine)            the slot for a window's copy: its own, a free one, else the oldest copy's
//   recoveryOffers(items, active)    what Mail offers when it opens: newest first, without the open windows' own
//   draftOfEntry(entry, slot)        the compose window's draft for an offered copy
//   windowCopy(io, slot)             one compose window's copy: one slot however many saves ask for it at once, its
//                                    writes and its removal in order, and no write once the window is gone (QA R13 MD-1)
//   saveReason(error)                why a save failed, for the status line: { key, params } of the locale files, or
//                                    { text } with the server's own words; null without an error

export const RECOVERY_SLOTS = 16;         // outbox.h RECOVER_SLOTS
export const LOCAL_IDLE_MS = 1500;        // the copy on this computer: this long after the last change
export const LOCAL_MAX_MS = 5000;         // or this long after the first unsaved one, while the person keeps typing
export const SERVER_IDLE_MS = 8000;       // the draft on the server: after a longer pause
export const SERVER_MAX_MS = 30000;       // or at least this often while there are changes

// s: { changedAt (the last change, 0 none), localAt, serverAt (the change each save last covered), unsavedSince,
// unsyncedSince (the first change neither save has yet, 0 none), saving (a server save is running) }
export function dueSaves(s, now) {
  const localDirty = s.changedAt > (s.localAt || 0), serverDirty = s.changedAt > (s.serverAt || 0);
  return {
    local: localDirty && (now - s.changedAt >= LOCAL_IDLE_MS || (s.unsavedSince > 0 && now - s.unsavedSince >= LOCAL_MAX_MS)),
    server: serverDirty && !s.saving && (now - s.changedAt >= SERVER_IDLE_MS || (s.unsyncedSince > 0 && now - s.unsyncedSince >= SERVER_MAX_MS)),
  };
}

const str = (v, max) => (typeof v === 'string' ? v.slice(0, max) : '');
const addrs = (l) => (Array.isArray(l) ? l.filter((a) => a && typeof a.email === 'string').slice(0, 500).map((a) => ({ name: str(a.name, 200), email: str(a.email, 320) })) : []);

// src: the window's own state as Compose.jsx srcOf makes it (format, account, recipients, subject, the document or the
// body, the original's block). Files can't be kept (an attachment is a descriptor of this session): their count is.
export function recoveryEntry(src, { at, draftUid = 0, draftFolder = '', attachments = 0, pictures = 0 } = {}) {
  return { v: 1, at: Number.isFinite(at) ? at : 0, src, ...(draftUid ? { draftUid, draftFolder: str(draftFolder, 200) } : {}),
    ...(attachments || pictures ? { lost: { attachments: attachments | 0, pictures: pictures | 0 } } : {}) };
}

export function worthKeeping(entry) {
  const s = entry && entry.src;
  if (!s || typeof s !== 'object') return false;
  const body = s.format === 'rich' ? str(s.doc && s.doc.t, 1e7) : str(s.body, 1e7);
  return !!(body.trim() || str(s.subject, 1000).trim() || addrs(s.to).length || addrs(s.cc).length || addrs(s.bcc).length);
}

const validItem = (it) => it && Number.isInteger(it.slot) && it.slot >= 0 && it.slot < RECOVERY_SLOTS && it.data && typeof it.data === 'object'
  && it.data.v === 1 && it.data.src && typeof it.data.src === 'object';

export function pickSlot(items, mine = null) {
  if (Number.isInteger(mine) && mine >= 0 && mine < RECOVERY_SLOTS) return mine;
  const used = new Map();
  for (const it of Array.isArray(items) ? items : []) if (it && Number.isInteger(it.slot)) used.set(it.slot, Number(it.data && it.data.at) || 0);
  for (let i = 0; i < RECOVERY_SLOTS; i++) if (!used.has(i)) return i;
  // every slot holds a copy: the oldest gives way
  let best = 0, at = Infinity;
  for (const [slot, a] of used) if (slot >= 0 && slot < RECOVERY_SLOTS && a < at) { at = a; best = slot; }
  return best;
}

export function recoveryOffers(items, active = []) {
  const mine = new Set(active);
  return (Array.isArray(items) ? items : []).filter((it) => validItem(it) && !mine.has(it.slot) && worthKeeping(it.data))
    .map((it) => ({ slot: it.slot, at: Number(it.data.at) || 0, subject: str(it.data.src.subject, 300), to: addrs(it.data.src.to).map((a) => a.email),
      lost: !!(it.data.lost && (it.data.lost.attachments || it.data.lost.pictures)), entry: it.data }))
    .sort((a, b) => b.at - a.at);
}

// The draft a compose window opens an offered copy with: its src (as Edit of a scheduled message does), the slot it
// goes on using, and the server draft it replaces when there was one.
export function draftOfEntry(entry, slot) {
  return { src: entry.src, recoverSlot: slot, ...(entry.draftUid ? { draftUid: entry.draftUid, draftFolder: entry.draftFolder || 'Drafts' } : {}) };
}

// Why a save on the server failed (QA ws226: the status line said "(connect)", lord-maild's code word). The sentences
// are the ones Add Account already uses; what the server itself answered is shown as it said it, on one line.
const NOT_REACHED = new Set(['connect', 'dns', 'offline', 'timeout', 'tls', 'greeting', 'denied', 'crash', 'unavailable', 'no-starttls', 'insecure']);
const NO_PASSWORD = new Set(['auth', 'no-password', 'need-pass', 'signin', 'oauth', 'oauth-server']);
export function saveReason(e) {
  if (!e) return null;
  const code = String(e.code || e.message || '').trim();
  if (NOT_REACHED.has(code)) return { key: 'mail.setup.result.offline' };
  if (NO_PASSWORD.has(code)) return { key: 'mail.setup.result.auth' };
  if (code === 'cert') return { key: 'mail.setup.result.cert' };
  if (code === 'hands.refused') return { key: 'mail.crypto.err.hands' };
  const said = String(e.message || '').replace(/\s+/g, ' ').trim();
  if ((code === 'server' || code === 'append') && said && said !== code) return { text: said.slice(0, 200) };
  return { key: 'mail.crypto.err.other', params: { code: code.slice(0, 40) || 'error' } };
}

// (QA Round 13, MD-1) One compose window's copy. A window closed while the server could not be reached asked for a slot
// twice: the close kept the copy, and the server save's failure kept it again before the first slot had come back.
// Both claimed one, two copies were written, and only the second slot was given back when the window closed: the
// first stayed taken (so Mail did not offer it) until Mail started again, and then a draft the person had discarded
// came back. Now a window claims one slot once, keeps its writes and its removal in the order they were asked, and
// writes nothing once it is gone (a save that failed after the window closed rewrote a copy the person may have just
// discarded); its slot is given back when what it had started has ended.
// io: { claim() -> Promise of a slot, put(slot, entry), del(slot), release(slot) }; slot: a recovered copy's own.
export function windowCopy(io, slot = null) {
  let mine = Number.isInteger(slot) && slot >= 0 && slot < RECOVERY_SLOTS ? slot : null;
  let claiming = null, closed = false, chain = Promise.resolve();
  const slotNow = () => {
    if (mine != null) return Promise.resolve(mine);
    if (!claiming) {
      claiming = Promise.resolve().then(() => io.claim()).then((s) => { mine = s; return s; }, (e) => { claiming = null; throw e; });
    }
    return claiming;
  };
  const queue = (fn) => { const p = chain.then(fn); chain = p.catch(() => {}); return p; };
  return {
    get slot() { return mine; },
    get closed() { return closed; },
    // true: written; false: the window is gone (nothing written). Rejects when the claim or the write failed.
    keep: (entry) => (closed ? Promise.resolve(false) : queue(async () => {
      if (closed) return false;
      const s = await slotNow();
      await io.put(s, entry);
      return true;
    })),
    // the copy goes (its draft is on the server, or the message went): after any write asked before it
    drop: () => queue(async () => {
      if (mine == null && claiming) { try { await claiming; } catch (e) { return false; } }
      if (mine == null) return false;
      await io.del(mine);
      return true;
    }),
    // the window is gone: no more writes; the slot is given back once what was started has ended
    close: () => {
      closed = true;
      return queue(async () => {
        if (mine == null && claiming) { try { await claiming; } catch (e) { /* no slot */ } }
        if (mine != null) io.release(mine);
      });
    },
  };
}
