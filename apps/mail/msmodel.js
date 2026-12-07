// msmodel.js — Microsoft accounts in full (Mail roadmap stage 5, docs/MAIL.md "Microsoft accounts in full"), the pure
// part (server/tests/mail_ms_model_test.mjs): which accounts can use Microsoft Graph, the services patch, the automatic
// replies form ↔ lord-maild's object, a server rule's form ↔ its object, and the error codes' message keys.
//
//   msAccounts(list)                  the Microsoft sign-in mail accounts
//   graphServices(a)                  { on, cal, card, tasks } of an account
//   graphPatch(a, on)                 the accounts-file patch that turns Graph on (with every service) or off
//   replyForm(obj, now) / replyObject(form)
//                                     lord-maild's {status,audience,start,end,internal,external} ↔ the form (dates as
//                                     "YYYY-MM-DD" and times as "HH:MM", in this computer's time)
//   replyProblem(form, now)           a message key when the form can't be saved, or ''
//   words(text)                       "a, b ,, c" → ["a","b","c"] (each ≤ 255 characters, at most 16)
//   ruleForm(rule) / ruleObject(form) a server rule ↔ its form
//   ruleProblem(form)                 a message key when the rule can't be saved, or ''
//   msErrorKey(code)                  lord-maild's error code → a message key

export const isMsAccount = (a) => !!a && a.kind === 'mail' && a.auth === 'oauth2' && a.oauth === 'microsoft';
export const msAccounts = (list) => (Array.isArray(list) ? list : []).filter(isMsAccount);

export function graphServices(a) {
  return { on: !!(a && a.graph), cal: !a || a.cal !== false, card: !a || a.card !== false, tasks: !a || a.tasks !== false };
}

export function graphPatch(a, on) {
  if (!isMsAccount(a)) return null;
  return on ? { graph: true, cal: true, card: true, tasks: true } : { graph: false };
}

const pad2 = (n) => String(n).padStart(2, '0');
const dateOf = (ms) => { const d = new Date(ms); return `${d.getFullYear()}-${pad2(d.getMonth() + 1)}-${pad2(d.getDate())}`; };
const timeOf = (ms) => { const d = new Date(ms); return `${pad2(d.getHours())}:${pad2(d.getMinutes())}`; };

export function parseLocal(date, time) {
  const dm = /^(\d{4})-(\d{2})-(\d{2})$/.exec(String(date || '').trim());
  const tm = /^(\d{1,2}):(\d{2})$/.exec(String(time || '').trim());
  if (!dm || !tm) return NaN;
  const [y, mo, d, h, mi] = [+dm[1], +dm[2], +dm[3], +tm[1], +tm[2]];
  if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59) return NaN;
  const ms = new Date(y, mo - 1, d, h, mi).getTime();
  const back = new Date(ms);
  return back.getDate() === d && back.getMonth() === mo - 1 ? ms : NaN;
}

export function replyForm(obj, now = Date.now()) {
  const o = obj && typeof obj === 'object' ? obj : {};
  const start = Number.isFinite(o.start) && o.start > 0 ? o.start : now;
  const end = Number.isFinite(o.end) && o.end > start ? o.end : start + 7 * 86400000;
  return {
    status: ['off', 'on', 'scheduled'].includes(o.status) ? o.status : 'off',
    audience: ['none', 'contacts', 'all'].includes(o.audience) ? o.audience : 'all',
    startDate: dateOf(start), startTime: timeOf(start), endDate: dateOf(end), endTime: timeOf(end),
    internal: String(o.internal || ''), external: String(o.external || ''),
  };
}

export const REPLY_MAX = 64 * 1024;

export function replyProblem(f, now = Date.now()) {
  if (!f) return 'mail.ms.reply.bad';
  if (String(f.internal).length > REPLY_MAX || String(f.external).length > REPLY_MAX) return 'mail.ms.reply.tooLong';
  if (f.status === 'scheduled') {
    const s = parseLocal(f.startDate, f.startTime), e = parseLocal(f.endDate, f.endTime);
    if (!Number.isFinite(s) || !Number.isFinite(e)) return 'mail.ms.reply.badDate';
    if (e <= s) return 'mail.ms.reply.endBeforeStart';
    if (e <= now) return 'mail.ms.reply.past';
  }
  if (f.status !== 'off' && !String(f.internal).trim()) return 'mail.ms.reply.empty';
  return '';
}

export function replyObject(f) {
  const o = { status: f.status, audience: f.audience, internal: String(f.internal || ''), external: f.audience === 'none' ? '' : String(f.external || '') };
  if (f.status === 'scheduled') { o.start = parseLocal(f.startDate, f.startTime); o.end = parseLocal(f.endDate, f.endTime); }
  return o;
}

export function words(text) {
  return String(text || '').split(/[,;\n]/).map((w) => w.trim()).filter((w) => w && w.length <= 255).slice(0, 16);
}

export function ruleForm(r) {
  const x = r && typeof r === 'object' ? r : {};
  const list = (a) => (Array.isArray(a) ? a.join(', ') : '');
  return {
    id: x.id || '', name: String(x.name || ''), enabled: x.enabled !== false, locked: !!x.locked,
    from: list(x.from), subject: list(x.subject), body: list(x.body),
    moveTo: String(x.moveTo || ''), markRead: !!x.markRead, importance: Number.isInteger(x.importance) ? x.importance : 0,
    category: String(x.category || ''), del: !!x.delete, stop: x.stop !== false && !!x.stop,
  };
}

export function ruleProblem(f) {
  if (!f || !String(f.name).trim()) return 'mail.ms.rule.noName';
  if (String(f.name).length > 255 || /[\u0000-\u001f]/.test(String(f.name))) return 'mail.ms.rule.badName';
  if (!words(f.from).length && !words(f.subject).length && !words(f.body).length) return 'mail.ms.rule.noCondition';
  if (!f.moveTo && !f.markRead && !f.importance && !String(f.category).trim() && !f.del) return 'mail.ms.rule.noAction';
  if (f.moveTo && f.del) return 'mail.ms.rule.moveAndDelete';
  if (String(f.category).length > 127) return 'mail.ms.rule.badCategory';
  return '';
}

export function ruleObject(f) {
  return {
    name: String(f.name).trim(), enabled: !!f.enabled, from: words(f.from), subject: words(f.subject), body: words(f.body),
    moveTo: f.del ? '' : String(f.moveTo || ''), markRead: !!f.markRead, importance: [0, 1, 2, 3].includes(f.importance) ? f.importance : 0,
    category: String(f.category || '').trim(), delete: !!f.del, stop: !!f.stop,
  };
}

const ERRORS = {
  'graph-consent': 'mail.ms.err.consent', 'graph-admin': 'mail.ms.err.admin', 'no-graph': 'mail.ms.err.off', offline: 'mail.ms.err.offline',
  locked: 'mail.ms.err.locked', 'bad-args': 'mail.ms.err.bad', busy: 'mail.ms.err.busy', server: 'mail.ms.err.server', 'hands.refused': 'mail.ms.err.hands',
};
export const msErrorKey = (code) => ERRORS[code] || 'mail.ms.err.server';
