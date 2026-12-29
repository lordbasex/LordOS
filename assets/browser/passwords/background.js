// background.js — between the pages, the person and LordOS (docs/PASSWORDS-BROWSER.md).
//
// Four rules, each in one place:
//   - who is asking is the browser's word (pageOf), never the page's;
//   - what a page declares is judged once, by verdict() (match.js);
//   - nothing is asked for but by a button of a sheet the person is looking at (desk.js);
//   - which login, and what to keep, is LordOS's own question, in its own window (host.js: pick, save). Here only the logins
//     already allowed on that address since the vault was opened are known.
// A secret only ever leaves here as the answer to the document it is for. Nothing is written anywhere.
import { ask } from './host.js';
import { setKey } from './key.js';
import { parseOrigin, sameSite, verdict } from './match.js';
import { desk } from './desk.js';

const api = globalThis.browser ?? globalThis.chrome;
const POPUP = api.runtime.getURL('popup.html');
const PAIR = api.runtime.getURL('pair.html');
const PICK_MS = 5_000;

// What a click in a page can do, at most: bring LordOS's question; and, in Chromium, fill a login allowed there before (the
// browser vouches that our menu was in sight). In Firefox, which can't vouch for it, that one is asked in the toolbar's popup,
// the one surface of the browser that no page can draw over or press in. (Only Firefox has getBrowserInfo.)
const VOUCHED = typeof api.runtime.getBrowserInfo !== 'function';

const siteOf = (host) => { try { return api.publicSuffix.getDomain(host) || ''; } catch { return ''; } };
const text = (v, max = 1024) => typeof v === 'string' && v.length > 0 && v.length <= max && !v.includes('\0');
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const judge = (page, m) => verdict(page, m, siteOf);

const table = desk();
const checking = new Map();        // tab → LordOS is being asked about it: the next page may load before it answers
const going = new Map();           // nonce → the fill on its way to a frame
const reports = new Map();         // tab → frames that answered the popup's question

// What was filled in a tab isn't offered to be kept when its form is sent: it came from there. After a yes for one time
// LordOS doesn't say so any more (nothing is allowed there by then), so it is remembered here, never the password itself:
// a digest with a salt of this worker's.
const filled = new Map();          // tab → digest of the site and the password
// One press of the person's is one question to LordOS, for a tab with all its frames: each frame can tell its own presses (content.js),
// and the browser tells the others that there was one, so without this a page with many frames had as many questions as frames. And
// where they type a lot, each key a press, no more than ten in a minute.
const spent = new Map();           // tab → when its last questions were
function onePress(tab, at) {
  const now = Date.now(), all = (spent.get(tab) || []).filter((t) => t <= now && now - t < 60_000), was = all.at(-1) ?? 0;       // (none to come: the clock was put back)
  if (typeof at !== 'number' || !(at >= 0 && at <= now) || (at > 0 ? at <= was : now - was <= 5000) || all.length >= 10) return false;      // 0: a press in another frame, known only by the browser's word, good for that long
  spent.set(tab, [...all, now]);
  return true;
}
const salt = crypto.getRandomValues(new Uint8Array(32));
async function digest(origin, password) {
  const t = new TextEncoder().encode(`${origin}\0${password}`), all = new Uint8Array(salt.length + t.length);
  all.set(salt); all.set(t, salt.length);
  return btoa(String.fromCharCode(...new Uint8Array(await crypto.subtle.digest('SHA-256', all))));
}

// Who is asking: only a page on https with an origin of its own (this extension isn't in any other). A sandboxed frame has "null"
// and gets nothing.
function pageOf(sender) {
  if (sender.id !== api.runtime.id || !sender.tab || typeof sender.tab.id !== 'number') return null;
  const at = parseOrigin(sender.origin);
  const url = parseOrigin(sender.url);
  if (!at || !at.https || !url || at.origin !== url.origin) return null;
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

const named = (page, l) => ({ origin: page.origin, id: l.id, user: l.user, host: l.host });
async function values(page, { login, what }) {
  // LordOS gives it only if the login is still the one that was shown
  const r = await ask(api, 'fill', { ...named(page, login), what });
  if (r.error) return { error: r.error };
  if (what === 'code') return { code: r.code };
  filled.set(page.tab, await digest(page.origin, r.password));
  return { user: r.user, password: r.password };
}

// ---- the pages ----

const fromPage = {
  // the person opened the menu in a field: a sheet with a button for each login allowed there, and one that asks LordOS
  async menu(page, m) {
    const v = judge(page, m);
    const what = m.what === 'code' ? 'code' : 'login';
    if (!v.menu) return { host: page.shown, verdict: v };
    const r = await ask(api, 'logins', { origin: page.origin });
    if (r.error) return { host: page.shown, verdict: v, error: r.error };
    const with_ = { origin: page.origin, verdict: v, actions: m.actions, what };
    const acts = { pick: { do: 'pick', ...with_ } };
    const logins = (r.logins || []).filter((l) => what !== 'code' || l.code);
    logins.forEach((l, i) => { acts[`l${i}`] = { do: 'fill', login: l, ...with_ }; });
    return table.show(surface(page), { host: page.shown, verdict: v, logins }, acts);
  },
  // and pressed one: the page must still be what it was
  async fill(page, m) {
    const act = table.take(surface(page), m.sheet, m.button);
    if (!act) return { error: 'gone' };                      // pressed twice, or the browser stopped this program since: the menu is read again
    if (act.origin !== page.origin || !same(act.verdict, judge(page, m)) || !same(act.actions, m.actions)) return { error: 'moved' };
    if (act.do === 'pick') {
      const r = await ask(api, 'pick', { origin: page.origin, what: act.what });
      return r.error ? { error: r.error } : values(page, { login: r.login, what: act.what });
    }
    if (VOUCHED) return values(page, act);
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
    if (!list || list.length >= 32 || list.some((f) => f.frame === page.frame) || !['login', 'user', 'code', 'none'].includes(m.form)) return {};
    list.push({ frame: page.frame, origin: page.origin, host: page.shown, form: m.form, verdict: judge(page, m) });
    return {};
  },
  async unlock(page) { return ask(api, 'unlock', { origin: page.origin }); },
  async pair() { return openPair(); },
  async lock() { return ask(api, 'lock'); },
  async generate() { return ask(api, 'generate'); },
  async open() { await ask(api, 'open'); return {}; },
  // a form was sent with a password the person typed: is it worth offering to keep?
  async captured(page, m) {
    if (page.incognito || !text(m.password) || typeof m.user !== 'string' || m.user.length > 1024) return {};
    if (!onePress(page.tab, m.press)) return {};
    const job = (async () => {
      if (filled.has(page.tab) && filled.get(page.tab) === await digest(page.origin, m.password)) return;
      const r = await ask(api, 'check', { origin: page.origin, user: m.user, password: m.password });
      // 'ask': nothing is allowed there with that user, and this is not told whether there is something
      if (r.error ? r.error !== 'locked' : r.status !== 'ask' && r.status !== 'changed') return;
      table.type(page.tab, { origin: page.origin, user: m.user, password: m.password, foreign: judge(page, m).place === 'foreign' });
      badge(page.tab);
      setTimeout(() => badge(page.tab), 61_000);                      // forgotten by then, unless it is being looked at
    })();
    checking.set(page.tab, job);
    await job;
    if (checking.get(page.tab) === job) checking.delete(page.tab);
    return {};
  },
  // the card in the page: it says there is something to keep; it can be sent away, or taken to LordOS, which asks
  async offer(page) {
    await checking.get(page.tab);
    const e = shownIn(page);
    return e ? { offer: { id: e.id, host: parseOrigin(e.origin).shown, user: e.user } } : {};
  },
  async dismiss(page, m) { const e = shownIn(page); if (!e || e.id !== m.id) return { error: 'moved' }; table.settled(page.tab, e); badge(page.tab); return {}; },
  async keep(page, m) { const e = shownIn(page); return e && e.id === m.id ? keep(page.tab, e) : { error: 'moved' }; },
};

// LordOS asks: a new one, that one's new password, never here, or not now. Whatever is said, it was asked
async function keep(tab, e) {
  let r = await ask(api, 'save', { origin: e.origin, user: e.user, password: e.password });
  if (r.error === 'locked') {
    const u = await ask(api, 'unlock', { origin: e.origin });
    if (u.error) return u;
    r = await ask(api, 'save', { origin: e.origin, user: e.user, password: e.password });
  }
  if (!r.error || r.error === 'cancelled') { table.settled(tab, e); badge(tab); }
  return r;
}
async function openPair() {
  try { await api.tabs.create({ url: PAIR }); return {}; } catch { return { error: 'unavailable' }; }
}

// only at the top, and only on the site it was typed in
const shownIn = (page) => {
  const e = table.typed(page.tab);
  return e && !e.foreign && page.frame === 0 && sameSite(e.origin, page.origin, siteOf) ? e : null;
};

// ---- the popup: one sheet at a time, made here, drawn there ----
//
// A screen: { ask: [text, …], who: [name, detail], notes: [[text, …]], buttons: [{ button, text, main }] }, or
// { list: [{ head, note, rows: [{ button?, name, detail, tools: [{ button?, text }] }], empty }], foot: [{ button, text }] }, or
// { say: [text, …], buttons }, or { code, left, who, buttons }. A tool without a button copies the row's name.

const pause = (ms) => new Promise((r) => setTimeout(r, ms));
// want: the frame there is no answer without. A computer with a lot to do may take longer than the others are given: it is waited
// for, two seconds at most, unless the browser says that nobody is there (a page of its own, one without https)
async function framesOf(tab, want = 0) {
  const list = [];
  let nobody = false;
  reports.set(tab, list);
  Promise.resolve(api.tabs.sendMessage(tab, { t: 'report' })).catch((e) => { nobody = /receiving end/i.test(e?.message); });
  await pause(180);
  const here = () => list.some((f) => f.frame === want);
  if (!here()) {
    for (let k = 0; k < 30 && !nobody && !here(); k++) await pause(60);
    if (here()) await pause(180);                            // the ones inside it are as late
  }
  if (reports.get(tab) === list) reports.delete(tab);          // (the popup closed and opened again: another list is being filled)
  // the page itself, then the frames that have a form to fill
  return list.sort((a, b) => a.frame - b.frame).filter((f) => f.frame === 0 || f.form !== 'none').slice(0, 6);
}

const put = (tab, screen, acts = {}) => table.show(table.popup(tab), screen, acts);
const say = (tab, ...what) => put(tab, { say: what, buttons: [{ button: 'close', text: 'close' }] });
const WHY = { unavailable: 'errUnavailable', none: 'errNone', off: 'errOff', denied: 'errDenied', refused: 'errDenied', mismatch: 'errMoved', busy: 'errBusy', 'too-many': 'errMany', moved: 'errMoved',
  ask: 'errMoved', cancelled: 'errCancelled', 'not-found': 'errNoForm' };
// locked, unlinked or turned off since the sheet was made: a new one says it, with what can be done
const failed = (tab, e) => (['locked', 'pair', 'off'].includes(e) ? sheet(tab) : say(tab, WHY[e] || 'errUnavailable'));

// chosen: the person was in a field of that page when they picked it: it goes to that form, not to the likeliest one.
// Without a login: which one is LordOS's question
function askFill(tab, f, l, what, chosen = false) {
  return put(tab, {
    ask: ['confirmFill', f.host], who: l ? [l.user || l.title, l.title] : null,
    notes: f.verdict.place === 'foreign' ? [['insideOther', f.host]] : [],
    buttons: [{ button: 'cancel', text: 'cancel' }, { button: 'fill', text: !l ? 'goOn' : what === 'code' ? 'fillCode' : 'fill', main: true }],
  }, { cancel: { do: 'nothing' }, fill: { do: l ? 'fill' : 'pick', frame: f.frame, origin: f.origin, verdict: f.verdict, login: l, what, chosen } });
}

const pairScreen = (tab) => put(tab, { say: ['pairFirst'], buttons: [{ button: 'pair', text: 'pairButton', main: true }] }, { pair: { do: 'pair' } });

async function sheet(tab) {
  const pick = table.asked(tab);
  const [frames, hello] = await Promise.all([framesOf(tab, pick ? pick.frame : 0), ask(api, 'hello')]);
  const state = hello.error || hello.state;
  if (state === 'pair') return pairScreen(tab);
  if (state === 'off') return put(tab, { say: ['errOff'], buttons: [{ button: 'open', text: 'openPasswords', main: true }] }, { open: { do: 'open' } });
  if (state !== 'ready' && state !== 'locked') return failed(tab, state);
  if (pick && state === 'ready') {
    // the login and the frame must be the ones that were picked, not just look alike
    const f = frames.find((x) => x.frame === pick.frame && x.origin === pick.origin);
    const now = f && f.verdict.send ? await ask(api, 'logins', { origin: f.origin }) : null;
    const l = now?.logins?.find((x) => x.id === pick.login.id);
    return l && same(l, pick.login) ? askFill(tab, f, l, pick.what, true) : failed(tab, 'moved');
  }
  const e = table.typed(tab);
  if (e) {
    return put(tab, { ask: ['askSave'], who: [e.user || '', parseOrigin(e.origin).shown], notes: [], buttons: [{ button: 'later', text: 'notNow' }, { button: 'save', text: 'saveMore', main: true }] },
      { later: { do: 'later', entry: e }, save: { do: 'save', entry: e } });
  }
  if (state === 'locked') return put(tab, { say: ['locked'], buttons: [{ button: 'unlock', text: 'unlock', main: true }] }, { unlock: { do: 'unlock', origin: frames.find((f) => f.frame === 0)?.origin } });

  const acts = { lock: { do: 'lock' }, open: { do: 'open' } }, list = [];
  for (const [i, f] of frames.entries()) {
    const what = f.form === 'code' ? 'code' : 'login', top = f.frame === 0;
    const head = [top ? 'thisPage' : 'insidePage', f.host];
    const r = await ask(api, 'logins', { origin: f.origin });
    const able = f.form !== 'none' && f.verdict.send, foreign = f.verdict.place === 'foreign';
    const go = { frame: f.frame, origin: f.origin, verdict: f.verdict, what };
    const add = (name, act) => { acts[name] = act; return name; };
    const rows = (r.logins || []).filter((l) => what !== 'code' || l.code).map((l, k) => {
      const n = `${i}-${k}`;
      const tools = [];
      if (top) {
        if (l.user) tools.push({ text: 'copyUser' });
        tools.push({ text: 'copyPassword', button: add(`c${n}`, { do: 'copy', origin: f.origin, login: l }) });
        if (l.code) tools.push({ text: 'seeCode', button: add(`s${n}`, { do: 'code', origin: f.origin, login: l }) });
      }
      return { name: l.user || l.title, detail: ['plain', l.title], face: l.title || l.user, tools, ...(able ? { button: add(`l${n}`, foreign ? { do: 'ask', f, login: l, what } : { do: 'fill', ...go, login: l }) } : {}) };
    });
    // and the way to any other: LordOS's window
    if (able) rows.push({ name: rows.length ? ['otherAccount'] : ['lookIn'], detail: ['lordosAsks'], pick: true, tools: [], button: add(`p${i}`, foreign ? { do: 'ask', f, login: null, what } : { do: 'pick', ...go }) });
    list.push({ head, note: f.form === 'none' || f.verdict.send ? null : f.verdict.why === 'away' ? ['sendsTo', f.verdict.to.join(', ')] : ['sendsUnknown'], empty: f.form === 'none' ? ['noForm'] : null, rows });
  }
  return put(tab, { list: list.length ? list : [{ head: null, note: null, rows: [], empty: ['noPage'] }], foot: [{ button: 'open', text: 'openPasswords' }, { button: 'lock', text: 'lock' }] }, acts);
}

// What each button does. It gets the action from the sheet and nothing from the popup. The answer is { done }, or another
// sheet to read: no answer ever goes on to do something the next sheet would have asked.
const DO = {
  async nothing() { return { done: true }; },
  async ask(tab, a) { return askFill(tab, a.f, a.login, a.what); },
  async unlock(tab, a) {
    const r = await ask(api, 'unlock', a.origin ? { origin: a.origin } : {});
    return r.error ? failed(tab, r.error) : sheet(tab);
  },
  async pair(tab) { const r = await openPair(); return r.error ? failed(tab, r.error) : { done: true }; },
  async open() { await ask(api, 'open'); return { done: true }; },
  async lock(tab) { const r = await ask(api, 'lock'); return r.error && r.error !== 'locked' ? failed(tab, r.error) : { done: true }; },
  // LordOS puts it in its own clipboard, and takes it out: it never comes here
  async copy(tab, a) { const r = await ask(api, 'copy', named({ origin: a.origin }, a.login)); return r.error ? failed(tab, r.error) : say(tab, 'copied'); },
  async code(tab, a) {
    const r = await ask(api, 'fill', { ...named({ origin: a.origin }, a.login), what: 'code' });
    return r.error ? failed(tab, r.error) : put(tab, { code: r.code, left: r.left, who: [a.login.user || a.login.title, a.login.title], buttons: [] });
  },
  async pick(tab, a) {
    const r = await ask(api, 'pick', { origin: a.origin, what: a.what });
    return r.error ? failed(tab, r.error) : DO.fill(tab, { ...a, login: r.login });
  },
  async fill(tab, a) {
    const nonce = crypto.randomUUID();
    going.set(nonce, { ...a, tab, at: Date.now() });
    try {
      const r = await api.tabs.sendMessage(tab, { t: 'pick', nonce, what: a.what, chosen: !!a.chosen }, { frameId: a.frame });
      return r && r.done ? { done: true } : failed(tab, (r && r.error) || 'not-found');
    } catch { return failed(tab, 'not-found'); } finally { going.delete(nonce); }
  },
  async later(tab, a) { table.settled(tab, a.entry); return { done: true }; },
  async save(tab, a) {
    const r = await keep(tab, a.entry);
    return !r.error || r.error === 'cancelled' ? { done: true } : failed(tab, r.error);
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
};

// ---- the page where the browser is allowed, once (pair.html): LordOS shows six digits, the person writes them there ----
const fromPair = {
  async start() {
    const h = await ask(api, 'hello');
    if (h.error || h.state === 'ready' || h.state === 'off') return h;
    if (h.state === 'locked') {
      const u = await ask(api, 'unlock');
      if (u.error || u.state !== 'open') return u.error ? u : { error: 'none' };
      const now = await ask(api, 'hello');               // it may be linked already: with the vault locked that couldn't be said
      if (now.error || now.state !== 'pair') return now;
    }
    return ask(api, 'pair');
  },
  async code(m) {
    if (!text(m.pair, 32) || !text(m.code, 6)) return { error: 'bad-request' };
    const r = await ask(api, 'code', { pair: m.pair, code: m.code });
    if (r.error) return r;
    try { await setKey(r.key); return { done: true }; } catch { return { error: 'unavailable' }; }
  },
};

api.runtime.onMessage.addListener((m, sender, reply) => {
  if (!m || typeof m !== 'object' || typeof m.t !== 'string') return false;
  let job;
  if (sender.id === api.runtime.id && sender.url === POPUP) job = Object.hasOwn(fromPopup, m.t) && fromPopup[m.t](m);
  else if (sender.id === api.runtime.id && sender.url === PAIR) job = Object.hasOwn(fromPair, m.t) && fromPair[m.t](m);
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
api.tabs.onRemoved.addListener((tab) => { spent.delete(tab); table.forget(tab); checking.delete(tab); reports.delete(tab); filled.delete(tab); });
