// actions.js — opening a compose window, and the draft of a reply, a reply to all or a forward. body is the Markdown and
// plain text modes' start; the rich text editor builds its document from quote (Compose.jsx startDoc): the header line and
// the original, quoted in a reply, as it was in a forward. When the original has HTML, quote.html is its safe tree (the
// reading pane's): HTML mode then keeps the original's look in a block of its own (quotemodel.js).
import { t, wm, mailAccounts } from '@lordos/sdk';
import { fullDate } from './util.js';
import { quote } from './md.js';

export function compose(draft) { wm.open('mail', { new: true, args: { compose: draft || {} } }); }

export function replyDraft(msg, mode) {
  const acct = msg.acct;
  const me = (mailAccounts.get(acct)?.email || '').toLowerCase();
  const from = msg.replyTo?.length ? msg.replyTo : msg.from || [];
  const subj = msg.subject || '';
  const quoteHead = t('mail.quoteHead', { date: fullDate(msg.date), name: msg.from?.[0]?.name || msg.from?.[0]?.email || '' });
  const body = `\n\n${quoteHead}\n${quote(msg.text || '')}`;
  if (mode === 'forward') {
    const head = [`---------- ${t('mail.forwarded')} ----------`, `${t('mail.from')}: ${(msg.from || []).map((a) => (a.name ? `${a.name} <${a.email}>` : a.email)).join(', ')}`,
      `${t('mail.date')}: ${fullDate(msg.date)}`, `${t('mail.subject')}: ${subj}`, `${t('mail.to')}: ${(msg.to || []).map((a) => a.email).join(', ')}`].join('\n');
    return { acct, kind: 'forward', subject: /^(fwd?|rv|tr):/i.test(subj) ? subj : `Fwd: ${subj}`, body: `\n\n${head}\n\n${msg.text || ''}`, quote: { head, text: msg.text || '', quoted: false, ...(msg.html ? { html: msg.html } : {}) },
      original: { acct, folder: msg.folder, uid: msg.uid, forward: true }, forwardAtts: msg };
  }
  const to = from.filter((a) => a.email.toLowerCase() !== me);
  const cc = mode === 'all' ? [...(msg.to || []), ...(msg.cc || [])].filter((a) => a.email.toLowerCase() !== me && !to.some((x) => x.email === a.email)) : [];
  const refs = [msg.refs, msg.msgid].filter(Boolean).join(' ').trim();
  return { acct, kind: 'reply', to: to.length ? to : from, cc, subject: /^re:/i.test(subj) ? subj : `Re: ${subj}`, body, quote: { head: quoteHead, text: msg.text || '', quoted: true, ...(msg.html ? { html: msg.html } : {}) },
    inReplyTo: msg.msgid, references: refs,
    original: { acct, folder: msg.folder, uid: msg.uid } };
}
