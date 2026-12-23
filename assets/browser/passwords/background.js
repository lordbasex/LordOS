// background.js — between the pages, the person and LordOS (docs/PASSWORDS-BROWSER.md).
//
// Three rules, each in one place:
//   - who is asking is the browser's word (pageOf), never the page's;
//   - what a page declares is judged once, by verdict() (match.js);
//   - nothing is given, kept or changed but by a button of a sheet the person is looking at (desk.js).
// A secret only ever leaves here as the answer to the document it is for. Nothing is written anywhere.
import { ask } from './host.js';
import { parseOrigin, sameSite, verdict } from './match.js';
import { desk } from './desk.js';

const api = globalThis.browser ?? globalThis.chrome;
const POPUP = api.runtime.getURL('popup.html');
const PICK_MS = 5_000;

// What a click in a page can do, at most: in Chromium, fill a login of that very address (the browser vouches that our menu
// was in sight); in Firefox, which can't vouch for it, nothing. Everything else is asked in the toolbar's popup, the one
// surface no page can draw over or press in. (Only Firefox has getBrowserInfo.)
const VOUCHED = typeof api.runtime.getBrowserInfo !== 'function';

const siteOf = (host) => { try { return api.publicSuffix.getDomain(host) || ''; } catch { return ''; } };
const text = (v, max = 1024) => typeof v === 'string' && v.length > 0 && v.length <= max && !v.includes('\0');
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const judge = (page, m) => verdict(page, m, siteOf);

const table = desk();
const checking = new Map();        // tab → LordOS is being asked about it: the next page may load before it answers
const going = new Map();           // nonce → the fill on its way to a frame
const reports = new Map();         // tab → frames that answered the popup's question

// Who is asking: only a page on http or https with an origin of its own. A sandboxed frame has "null" and gets nothing.
function pageOf(sender) {
  if (sender.id !== api.runtime.id || !sender.tab || typeof sender.tab.id !== 'number') return null;
  const at = parseOrigin(sender.origin);
  const url = parseOrigin(sender.url);
  if (!at || !url || at.origin !== url.origin) return null;
  return { ...at, tab: sender.tab.id, frame: typeof sender.frameId === 'number' ? sender.frameId : -1, incognito: !!sender.tab.incognito };
}
const surface = (page) => `page:${page.tab}:${page.frame}`;

function badge(tab) {
  Promise.resolve(api.action.setBadgeText({ tabId: tab, text: table.waiting(tab) ? '1' : '' })).catch(() => {});
}
async function openPopup(tab) {
  badge(tab);
  try { await api.action.openPopup(); return { outside: true, opened: true }; } catch { return { outside: true }; }
}

const seen = (l) => ({ user: l.user, host: l.host, kind: l.kind });
async function values(page, { login, what, how }) {
  // LordOS gives it only if the login is still the one that was shown
  const r = await ask(api, 'fill', { id: login.id, origin: page.origin, what, how, seen: seen(login) });
  if (r.error) return { error: r.error };
  return what === 'code' ? { code: r.code } : { user: r.user, password: r.password };
}

// ---- the pages ----

const fromPage = {
  // the person opened the menu in a field: a sheet with one button per login
  async menu(page, m) {
    const v = judge(page, m);
    if (!v.menu) return { host: page.shown, verdict: v };
    const r = await ask(api, 'logins', { origin: page.origin });
    if (r.error) return { host: page.shown, verdict: v, error: r.error };
    const acts = {};
    r.logins.forEach((l, i) => { if (l.kind !== 'insecure') acts[`l${i}`] = { login: l, origin: page.origin, verdict: v, actions: m.actions, what: m.what === 'code' ? 'code' : 'login' }; });
    return table.show(surface(page), { host: page.shown, https: page.https, verdict: v, logins: r.logins }, acts);
  },
  // and pressed one: the page must still be what it was
  async fill(page, m) {
    const act = table.take(surface(page), m.sheet, m.button);
    if (!act || act.origin !== page.origin || !same(act.verdict, judge(page, m)) || !same(act.actions, m.actions)) return { error: 'moved' };
    if (VOUCHED && act.login.kind === 'exact') return values(page, { login: act.login, what: act.what, how: 'exact' });
    table.pick(page.tab, { frame: page.frame, origin: page.origin, login: act.login, what: act.what });
    return openPopup(page.tab);
  },
  // a fill confirmed in the popup, on its way: only for the frame, the origin and the verdict it was confirmed with
  async picked(page, m) {
    const g = going.get(m.nonce);
    going.delete(m.nonce);
    if (!g || Date.now() - g.at > PICK_MS || g.tab !== page.tab || g.frame !== page.frame || g.origin !== page.origin) return { error: 'denied' };
    return same(g.verdict, judge(page, m)) && g.verdict.send ? values(page, g) : { error: 'moved' };
  },
  async here(page, m) {
    const list = reports.get(page.tab);
    if (!list || list.length >= 32 || !['login', 'user', 'code', 'none'].includes(m.form)) return {};
    list.push({ frame: page.frame, origin: page.origin, host: page.shown, form: m.form, verdict: judge(page, m) });
    return {};
  },
  async unlock() { return ask(api, 'unlock'); },
  async generate() { return ask(api, 'generate'); },
  async open() { await ask(api, 'open'); return {}; },
  // a form was sent with a password the person typed (or we filled): is it worth offering to keep?
  async captured(page, m) {
    if (page.incognito || !text(m.password) || typeof m.user !== 'string' || m.user.length > 1024) return {};
    const job = (async () => {
      const r = await ask(api, 'check', { origin: page.origin, user: m.user, password: m.password });
      if (r.error ? r.error !== 'locked' : r.status !== 'new' && r.status !== 'changed') return;
      table.type(page.tab, { origin: page.origin, user: m.user, password: m.password, foreign: judge(page, m).place === 'foreign' });
      badge(page.tab);
      setTimeout(() => badge(page.tab), 61_000);                      // forgotten by then, unless it is being looked at
    })();
    checking.set(page.tab, job);
    await job;
    if (checking.get(page.tab) === job) checking.delete(page.tab);
    return {};
  },
  // the card in the page: it says there is something to keep; it can be sent away or taken to the popup, never answered
  async offer(page) {
    await checking.get(page.tab);
    const e = shownIn(page);
    return e ? { offer: { id: e.id, host: parseOrigin(e.origin).shown, user: e.user } } : {};
  },
  async dismiss(page, m) { const e = shownIn(page); if (!e || e.id !== m.id) return { error: 'moved' }; table.settled(page.tab, e); badge(page.tab); return {}; },
  async review(page, m) { const e = shownIn(page); return e && e.id === m.id ? openPopup(page.tab) : { error: 'moved' }; },
};

// only at the top, and only on the site it was typed in
const shownIn = (page) => {
  const e = table.typed(page.tab);
  return e && !e.foreign && page.frame === 0 && sameSite(e.origin, page.origin, siteOf) ? e : null;
};

// ---- the popup: one sheet at a time, made here, drawn there ----
//
// A screen: { ask: [text, …], who: [name, detail], notes: [[text, …]], buttons: [{ button, text, main }] }, or
// { list: [{ head, note, rows: [{ button?, name, detail }], empty }] }, or { say: [text, …], buttons }.

async function framesOf(tab) {
  const list = [];
  reports.set(tab, list);
  Promise.resolve(api.tabs.sendMessage(tab, { t: 'report' })).catch(() => {});
  await new Promise((r) => setTimeout(r, 180));
  reports.delete(tab);
  // the page itself, then the frames that have a form to fill
  return list.sort((a, b) => a.frame - b.frame).filter((f) => f.frame === 0 || f.form !== 'none').slice(0, 6);
}

const put = (tab, screen, acts = {}) => table.show(table.popup(tab), screen, acts);
const say = (tab, ...what) => put(tab, { say: what, buttons: [{ button: 'close', text: 'close' }] });
const WHY = { unavailable: 'errUnavailable', none: 'errNone', off: 'errOff', denied: 'errDenied', mismatch: 'errMoved', busy: 'errBusy', moved: 'errMoved', cancelled: 'errCancelled', 'not-found': 'errNoForm' };
const failed = (tab, e) => say(tab, WHY[e] || 'errUnavailable');

// chosen: the person was in a field of that page when they picked it: it goes to that form, not to the likeliest one
function askFill(tab, f, l, what, chosen = false) {
  const other = l.kind === 'site';
  const fill = (how) => ({ do: 'fill', frame: f.frame, origin: f.origin, verdict: f.verdict, login: l, what, how, chosen });
  return put(tab, {
    ask: ['confirmFill', f.host], who: [l.user || l.title, l.title],
    notes: [f.verdict.place === 'foreign' && ['insideOther', f.host], other && ['otherHost', l.host, f.host]].filter(Boolean),
    buttons: [{ button: 'cancel', text: 'cancel' }, other && { button: 'always', text: 'alwaysHere' }, { button: 'fill', text: other ? 'useOnce' : 'fill', main: true }].filter(Boolean),
  }, { cancel: { do: 'nothing' }, fill: fill(other ? 'once' : 'exact'), ...(other ? { always: fill('always') } : {}) });
}

async function askSave(tab, e) {
  const host = parseOrigin(e.origin).shown;
  const later = { button: 'later', text: 'notNow' };
  const screen = (what, notes, buttons) => ({ ask: [what], who: [e.user || '', host], notes, buttons });
  const r = await ask(api, 'check', { origin: e.origin, user: e.user, password: e.password });
  if (r.error === 'locked') return put(tab, screen('askSave', [['lockedSave']], [later, { button: 'unlock', text: 'unlock', main: true }]), { later: { do: 'later', entry: e }, unlock: { do: 'unlock' } });
  if (r.error) return failed(tab, r.error);
  if (r.status === 'same' || r.status === 'never') { table.settled(tab, e); return say(tab, 'alreadyKept'); }
  const apart = { do: 'save', entry: e };
  if (r.status === 'new') {
    return put(tab, screen('askSave', [], [{ button: 'never', text: 'never' }, later, { button: 'save', text: 'save', main: true }]), { never: { do: 'never', entry: e }, later: { do: 'later', entry: e }, save: apart });
  }
  const update = { do: 'save', entry: e, over: r.match };
  if (r.match.kind === 'exact') return put(tab, screen('askUpdate', [], [later, { button: 'update', text: 'update', main: true }]), { later: { do: 'later', entry: e }, update });
  // the one like it was saved for another host of the site: keeping it apart is the plain answer
  return put(tab, screen('askSave', [['otherKept', r.match.host]], [later, { button: 'update', text: 'updateThat' }, { button: 'save', text: 'saveApart', main: true }]), { later: { do: 'later', entry: e }, update, save: apart });
}

async function sheet(tab) {
  const pick = table.asked(tab);
  const [frames, hello] = await Promise.all([framesOf(tab), ask(api, 'hello')]);
  const state = hello.error ? 'unavailable' : hello.state;
  if (state !== 'ready' && state !== 'locked') return failed(tab, state);
  if (pick && state === 'ready') {
    // the login and the frame must be the ones that were picked, not just look alike
    const f = frames.find((x) => x.frame === pick.frame && x.origin === pick.origin);
    const now = f && f.verdict.send ? await ask(api, 'logins', { origin: f.origin }) : null;
    const l = now?.logins?.find((x) => x.id === pick.login.id);
    return l && same(l, pick.login) ? askFill(tab, f, l, pick.what, true) : failed(tab, 'moved');
  }
  const e = table.typed(tab);
  if (e) return askSave(tab, e);
  if (state === 'locked') return put(tab, { say: ['locked'], buttons: [{ button: 'unlock', text: 'unlock', main: true }] }, { unlock: { do: 'unlock' } });
  if (!frames.length) return say(tab, 'noPage');

  const acts = {}, list = [];
  for (const [i, f] of frames.entries()) {
    const code = f.form === 'code';
    const r = await ask(api, 'logins', { origin: f.origin });
    const logins = (r.logins || []).filter((l) => !code || l.code);
    list.push({
      head: f.frame === 0 ? ['thisPage', f.host] : ['insidePage', f.host],
      note: f.form === 'none' || f.verdict.send ? null : f.verdict.why === 'away' ? ['sendsTo', f.verdict.to.join(', ')] : ['sendsUnknown'],
      empty: logins.length ? (f.form === 'none' ? ['noForm'] : null) : [code ? 'noCodes' : 'noLogins'],
      rows: logins.map((l, k) => {
        const able = l.kind !== 'insecure' && f.form !== 'none' && f.verdict.send;
        const button = `l${i}-${k}`;
        if (able) {
          acts[button] = l.kind === 'exact' && f.verdict.place !== 'foreign'
            ? { do: 'fill', frame: f.frame, origin: f.origin, verdict: f.verdict, login: l, what: code ? 'code' : 'login', how: 'exact' }
            : { do: 'ask', f, login: l, what: code ? 'code' : 'login' };
        }
        return { name: l.user || l.title, detail: l.kind === 'site' ? ['savedFor', l.host] : l.kind === 'insecure' ? ['insecure'] : ['plain', l.title], face: l.title || l.user, ...(able ? { button } : {}) };
      }),
    });
  }
  return put(tab, { list }, acts);
}

// What each button does. It gets the action from the sheet and nothing from the popup. The answer is { done }, or another
// sheet to read: no answer ever goes on to do something the next sheet would have asked.
const DO = {
  async nothing() { return { done: true }; },
  async ask(tab, a) { return askFill(tab, a.f, a.login, a.what); },
  async unlock(tab) {
    const r = await ask(api, 'unlock');
    return r.error ? failed(tab, r.error) : sheet(tab);
  },
  async fill(tab, a) {
    const nonce = crypto.randomUUID();
    going.set(nonce, { ...a, tab, at: Date.now() });
    try {
      const r = await api.tabs.sendMessage(tab, { t: 'pick', nonce, what: a.what, chosen: !!a.chosen }, { frameId: a.frame });
      if (r && r.error === 'locked') return sheet(tab);
      return r && r.done ? { done: true } : failed(tab, (r && r.error) || 'not-found');
    } catch { return failed(tab, 'not-found'); } finally { going.delete(nonce); }
  },
  async later(tab, a) { table.settled(tab, a.entry); return { done: true }; },
  async never(tab, a) {
    const r = await ask(api, 'never', { origin: a.entry.origin });
    if (r.error) return failed(tab, r.error);
    table.settled(tab, a.entry);
    return { done: true };
  },
  async save(tab, { entry: e, over }) {
    // over: the entry that was named, as it was then. LordOS refuses if it isn't that any more.
    const r = await ask(api, 'save', { origin: e.origin, user: e.user, password: e.password,
      ...(over ? { id: over.id, rev: over.rev, ...(over.kind === 'site' ? { other: true } : {}) } : {}) });
    if (r.error === 'mismatch') return sheet(tab);            // it changed meanwhile: asked again as it is now
    if (r.error === 'locked') return sheet(tab);
    if (r.error) return failed(tab, r.error);
    table.settled(tab, e);
    return { done: true };
  },
};

const fromPopup = {
  async sheet(m) { return typeof m.tab === 'number' ? sheet(m.tab) : { error: 'bad-request' }; },
  async press(m) {
    if (typeof m.tab !== 'number') return { error: 'bad-request' };
    const act = table.take(table.popup(m.tab), m.sheet, m.button);
    const out = act ? await DO[act.do](m.tab, act) : failed(m.tab, 'moved');
    badge(m.tab);
    return out;
  },
  async open() { await ask(api, 'open'); return {}; },
};

api.runtime.onMessage.addListener((m, sender, reply) => {
  if (!m || typeof m !== 'object' || typeof m.t !== 'string') return false;
  let job;
  if (sender.id === api.runtime.id && sender.url === POPUP) job = Object.hasOwn(fromPopup, m.t) && fromPopup[m.t](m);
  else {
    const page = pageOf(sender);
    job = page && Object.hasOwn(fromPage, m.t) && fromPage[m.t](page, m);
  }
  if (!job) { reply({ error: 'denied' }); return false; }
  job.then(reply, () => reply({ error: 'unavailable' }));
  return true;
});

// The popup holds a port while it is open: that is how we know what the person is looking at.
api.runtime.onConnect.addListener((port) => {
  const tab = Number(port.name.replace(/^popup:/, ''));
  if (port.sender?.id !== api.runtime.id || port.sender.url !== POPUP || !Number.isInteger(tab)) { port.disconnect(); return; }
  table.opened(tab);
  port.onDisconnect.addListener(() => { table.closed(tab); badge(tab); });
});
api.tabs.onRemoved.addListener((tab) => { table.forget(tab); checking.delete(tab); reports.delete(tab); });
