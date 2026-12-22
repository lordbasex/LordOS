// actionmodel.js — the changes of a mailbox the window shows before the server has made them (delete, archive, move,
// junk, flag, pin, read, labels). Pure; server/tests/mail_action_model_test.mjs.
//
// lord-maild changes its cache when it takes the request (a message that is moved or deleted leaves every list, a flag
// changes: maild.c, store_leaving) and only then tells the server, so Main.jsx doesn't wait for the answer: it reads
// the list again at once and opens the next message. When the server doesn't make the change lord-maild puts its cache
// back and answers with why; the window reads the list again and says so with these texts.

// the message that takes the place of the one that leaves: the next one down the list, else the one above
export function successor(neighbour, key) {
  if (typeof neighbour !== 'function' || !key) return null;
  const n = neighbour(key, 1) || neighbour(key, -1);
  return n && n.it ? n.it : null;
}

export const sameMessage = (a, b) => !!a && !!b && a.acct === b.acct && a.folder === b.folder && a.uid === b.uid;

// "Read / Unread" decides from the selection, so the selection must know what the window did to the message (QA ws216: an
// open message, marked read by opening it, was "marked read" again instead of unread). A conversation carries unreadN.
//   isUnread(it)        what the command sees: it marks read when true, unread when false
//   withRead(x, read)   the selection after the command (and put back with !read when the server refuses)
//   openedRead(x)       the selection after opening marked its message read: one unread less in a conversation
export const isUnread = (it) => !!it && (it.unreadN !== undefined ? it.unreadN > 0 : !it.seen);
export const withRead = (x, read) => ({ ...x, seen: !!read, ...(x.unreadN !== undefined ? { unreadN: read ? 0 : 1 } : {}) });
export const openedRead = (x) => ({ ...x, seen: true, ...(x.unreadN !== undefined ? { unreadN: Math.max(0, x.unreadN - 1) } : {}) });

// why a change was not made → { key, args } for t(): no connection and an agent's refused input have their own words;
// anything else shows what the
// server said, as one clean line of at most 160 characters (it is the server's text: never markup, never long)
export function failure(e) {
  const code = e && typeof e.code === 'string' ? e.code : '';
  if (code === 'offline') return { key: 'mail.action.failedOffline', args: {} };
  // refused to an AI agent's input (a permanent delete, maild.c/imap.c hands.refused): not the server's doing, and never
  // the raw code (RC1-08)
  if (code === 'hands.refused' || (e && e.message === 'hands.refused')) return { key: 'mail.crypto.err.hands', args: {} };
  const raw = e && typeof e.message === 'string' && e.message && e.message !== code ? e.message : code;
  const reason = String(raw || '').replace(/[\u0000-\u001f\u007f]+/g, ' ').replace(/\s+/g, ' ').trim().slice(0, 160);
  return reason ? { key: 'mail.action.failed', args: { reason } } : { key: 'mail.action.failedPlain', args: {} };
}
