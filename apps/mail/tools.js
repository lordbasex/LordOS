// tools.js — Mail's stage 7 tools (docs/MAIL.md "Beyond the classic client"): the file (tools.json in Mail's data folder,
// toolsmodel.js has the rules) and what runs while Mail is open:
//   - new inbox mail: a blocked sender's goes to Junk, an unknown sender's waits in the screener's folder, invoices and
//     receipts go to their folder (arrivalAction);
//   - Snooze moves a message to its folder and back to the inbox, unread, when its time comes (checked every minute and
//     at start);
//   - quick steps run their closed list of actions on the selected message.
// Display and sorting choices only: no security meaning; lord-maild does the moves through its usual requests.
// While Mail is closed too: every change of the lists goes to lord-maild ("tools-set", server/src/mail/toolsd.c), which
// then sorts the Inbox's new mail and wakes the snoozed messages itself; once it has said so, this runner stands aside and
// only drops what lord-maild woke ("tools-woke").
import { mailRequest, onMailEvent, t, useStore, reminders, wm } from '@lordos/sdk';
import { fileStore } from './store.js';
import { normalizeTools, arrivalAction, addAddr, dropAddr, dueSnoozes, normEmail } from './toolsmodel.js';

export const mailTools = fileStore('tools.json', 'mailTools', normalizeTools);
export const useTools = () => useStore(mailTools);
export const setTools = (fn) => mailTools.set((v) => normalizeTools(fn(v)));

const isInbox = (folder) => String(folder || '').toUpperCase() === 'INBOX';

// the folder this tool keeps for an account, made (in the person's language) the first time
export async function toolFolder(acct, kind) {
  const have = mailTools.get().folders?.[acct]?.[kind];
  if (have) return have;
  const name = t(`mail.tools.folder.${kind}`);
  await mailRequest('create-folder', { acct, name }).catch(() => {});
  setTools((v) => ({ ...v, folders: { ...v.folders, [acct]: { ...(v.folders?.[acct] || {}), [kind]: name } } }));
  return name;
}

async function junkOf(acct) {
  try {
    const r = await mailRequest('folders', {});
    const a = (r.accounts || []).find((x) => x.id === acct);
    const j = (a?.folders || []).find((f) => f.special === 'junk');
    return j ? j.name : 'Junk';
  } catch (e) { return 'Junk'; }
}

// by: who moves it, for Hands' events (handseventsmodel.js byOf): 'rule' (an arrival rule, a snooze waking) or 'person'
const move = (acct, folder, uid, to, by) => mailRequest('move', { acct, folder, uids: [uid], to }, { by }).catch(() => {});

let serverTools = false;          // lord-maild keeps the lists and runs them (toolsd.c)
let sentKey = '';
function sendTools() {
  const v = mailTools.get();
  const key = JSON.stringify(v);
  if (key === sentKey) return;
  sentKey = key;
  ensureFolders().catch(() => {});
  mailRequest('tools-set', { tools: v }).then((r) => { serverTools = !!r?.server; }).catch(() => { serverTools = false; sentKey = ''; });
}

async function onArrival(ev) {
  if (ev.ev === 'tools-woke') {
    setTools((v) => ({ ...v, snoozed: v.snoozed.filter((x) => !(x.acct === ev.acct && x.until === ev.until && (x.subject || '') === (ev.subject || ''))) }));
    return;
  }
  if (serverTools) return;
  if (ev.ev !== 'new' || !isInbox(ev.folder) || !Array.isArray(ev.msgs)) return;
  const tools = mailTools.get();
  for (const m of ev.msgs) {
    const what = arrivalAction(tools, m);
    if (!what || !Number.isInteger(m.uid)) continue;
    const to = what === 'block' ? await junkOf(ev.acct) : await toolFolder(ev.acct, what === 'screen' ? 'screen' : 'receipts');
    await move(ev.acct, ev.folder, m.uid, to, 'rule');
  }
}

// the screener's answer for a sender: approved mail goes back to the inbox; turned down, to Junk from now on
export async function screen(it, approve) {
  const e = normEmail(it?.email);
  if (!e) return;
  setTools((v) => ({ ...v, approved: approve ? addAddr(v.approved, e) : dropAddr(v.approved, e), blocked: approve ? dropAddr(v.blocked, e) : addAddr(v.blocked, e) }));
  await move(it.acct, it.folder, it.uid, approve ? 'INBOX' : await junkOf(it.acct));
}

// when the screener is turned on, the senders already in the inbox are known
export async function seedApproved(accts) {
  const found = [];
  for (const acct of accts) {
    try {
      const r = await mailRequest('list', { acct, folder: 'INBOX', threaded: false, filter: 'all', offset: 0, count: 500 });
      for (const it of r.items || []) if (it.email) found.push(it.email);
    } catch (e) { /* offline: they pass the screener once */ }
  }
  setTools((v) => ({ ...v, screener: true, approved: found.reduce(addAddr, v.approved) }));
}

export function toggleVip(email) {
  const e = normEmail(email);
  if (!e) return;
  setTools((v) => ({ ...v, vip: v.vip.includes(e) ? dropAddr(v.vip, e) : addAddr(v.vip, e) }));
}

export function toggleLater(it) {
  if (!it?.uid) return;
  setTools((v) => {
    const has = v.later.some((x) => x.acct === it.acct && x.folder === it.folder && x.uid === it.uid);
    return { ...v, later: has ? v.later.filter((x) => !(x.acct === it.acct && x.folder === it.folder && x.uid === it.uid))
      : [...v.later, { acct: it.acct, folder: it.folder, uid: it.uid, subject: it.subject || '', from: it.from || it.email || '', date: it.date || 0 }] };
  });
}
export const isLater = (tools, it) => !!it && tools.later.some((x) => x.acct === it.acct && x.folder === it.folder && x.uid === it.uid);

// Snooze: into the account's Snoozed folder; found there again by date and subject when the time comes
export async function snooze(it, until) {
  if (!it?.uid) return;
  const to = await toolFolder(it.acct, 'snoozed');
  await move(it.acct, it.folder, it.uid, to, 'person');
  setTools((v) => ({ ...v, snoozed: [...v.snoozed, { acct: it.acct, folder: to, uid: it.uid, subject: it.subject || '', from: it.from || '', until, date: it.date || 0 }] }));
}

async function wake() {
  if (serverTools) return;
  const due = dueSnoozes(mailTools.get(), Date.now());
  for (const s of due) {
    try {
      const r = await mailRequest('list', { acct: s.acct, folder: s.folder, threaded: false, filter: 'all', offset: 0, count: 500 });
      const hit = (r.items || []).find((x) => (x.subject || '') === s.subject && (!s.date || x.date === s.date));
      if (hit) {
        await mailRequest('flag', { acct: s.acct, folder: s.folder, uids: [hit.uid], remove: ['seen'] }, { by: 'rule' }).catch(() => {});
        await move(s.acct, s.folder, hit.uid, 'INBOX', 'rule');
      }
    } catch (e) { continue; }      /* offline: tried again in a minute */
    setTools((v) => ({ ...v, snoozed: v.snoozed.filter((x) => x !== s && !(x.acct === s.acct && x.uid === s.uid && x.until === s.until)) }));
  }
}

// quick steps: the closed actions (toolsmodel.js QUICK_ACTIONS) on one message, in order
export async function runQuickStep(step, it, { archive, task } = {}) {
  if (!it) return;
  const base = { acct: it.acct, folder: it.folder, uids: [it.uid] };
  for (const a of step.actions) {
    if (a.do === 'read') await mailRequest('flag', { ...base, add: ['seen'] }, { by: 'person' }).catch(() => {});
    else if (a.do === 'unread') await mailRequest('flag', { ...base, remove: ['seen'] }, { by: 'person' }).catch(() => {});
    else if (a.do === 'flag') await mailRequest('flag', { ...base, add: ['flagged'] }, { by: 'person' }).catch(() => {});
    else if (a.do === 'task') await (task || toTask)(it);
    else if (a.do === 'junk') { await move(it.acct, it.folder, it.uid, await junkOf(it.acct), 'person'); return; }
    else if (a.do === 'archive' && archive) { await archive(it); return; }
    else if (a.do === 'move' && a.folder !== it.folder) { await move(it.acct, it.folder, it.uid, a.folder); return; }
  }
}

let started = false;
export function startTools() {
  if (started) return;
  started = true;
  onMailEvent((ev) => { onArrival(ev).catch(() => {}); });
  sendTools();
  mailTools.subscribe?.(() => sendTools());
  setTimeout(() => { wake().catch(() => {}); }, 5000);
  setInterval(() => { wake().catch(() => {}); }, 60000);
}

// Mail ↔ Notes ↔ Tasks (Mail stage 7): a link to the message, which Notes opens back in Mail
export const mailLink = (it) => `lordos-mail:${it.acct}/${it.uid}/${encodeURIComponent(it.folder)}`;

// a reminder in the first task list, titled by the subject, with the sender and the link in its notes
export async function toTask(it) {
  if (!it?.uid) return false;
  const lists = await reminders.lists().catch(() => []);
  const list = (lists || []).find((x) => x.todos);
  if (!list) return false;
  await reminders.save(list.id, { title: it.subject || t('mail.noSubject'), notes: `${it.from || it.email || ''}\n${mailLink(it)}` });
  return true;
}

// a note in Notes with the message's subject, sender and a link back
export function toNote(it, text = '') {
  if (!it?.uid) return;
  const body = `# ${String(it.subject || t('mail.noSubject')).replace(/[\r\n]+/g, ' ')}\n\n${String(it.from || it.email || '')}\n\n[${t('mail.notes.openInMail')}](${mailLink(it)})\n\n${String(text).slice(0, 15000)}\n`;
  wm.open('notes', { args: { create: { body }, nonce: Date.now() } });
}

// lord-maild only moves mail to folders Mail already made: the screener's and the receipts' are made when they are on
async function ensureFolders() {
  const v = mailTools.get();
  if (!v.screener && !v.receipts) return;
  const r = await mailRequest('folders', {}).catch(() => null);
  for (const a of r?.accounts || []) {
    if (v.screener) await toolFolder(a.id, 'screen');
    if (v.receipts) await toolFolder(a.id, 'receipts');
  }
}
