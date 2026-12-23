// background.js — between the pages and LordOS (docs/PASSWORDS-BROWSER.md, "The path").
//
// A page's origin is always the browser's word for the document that is asking (sender.origin), never something a page
// or a content script says. A secret only ever leaves here as the answer to the document that asked for it. Nothing
// is written anywhere: what waits for "Save?" lives in this memory for a minute.
import { ask } from './host.js';
import { parseOrigin, sameSite, formRisk, framePlace } from './match.js';

const api = globalThis.browser ?? globalThis.chrome;
const POPUP = api.runtime.getURL('popup.html');
const PENDING_MS = 60_000;
const PICK_MS = 5_000;

// Firefox can't say whether our menu was really in sight, so there a click in a page is only a proposal: it is confirmed in
// the toolbar's popup. (Only Firefox has getBrowserInfo.)
const OUTSIDE = typeof api.runtime.getBrowserInfo === 'function';
const PROPOSAL_MS = 60_000;

const siteOf = (host) => { try { return api.publicSuffix.getDomain(host) || ''; } catch { return ''; } };

const pending = new Map();         // tab → { origin, user, password, status, id, foreign, at }
const checking = new Map();        // tab → LordOS is being asked about it: the next page may load before it answers
const picks = new Map();           // nonce → { tab, frame, origin, id, what, also, at }
const proposals = new Map();       // tab → the login picked in a page, waiting for the popup
const reports = new Map();         // tab → frames that answered the popup's question

const text = (v, max = 1024) => typeof v === 'string' && v.length > 0 && v.length <= max && !v.includes('\0');

// Who is asking: only a page on http or https with an origin of its own. A sandboxed frame has "null" and gets nothing.
function pageOf(sender) {
  if (sender.id !== api.runtime.id || !sender.tab || typeof sender.tab.id !== 'number') return null;
  const at = parseOrigin(sender.origin);
  const url = parseOrigin(sender.url);
  if (!at || !url || at.origin !== url.origin) return null;
  return { ...at, tab: sender.tab.id, frame: sender.frameId || 0, incognito: !!sender.tab.incognito };
}

const placeOf = (page, m) => framePlace(page.origin, Array.isArray(m.ancestors) ? m.ancestors.slice(0, 16) : null, page.frame !== 0, siteOf);

function badge(tab) {
  const on = pending.has(tab) || proposals.has(tab);
  Promise.resolve(api.action.setBadgeText({ tabId: tab, text: on ? '1' : '' })).catch(() => {});
}

function waiting(tab) {
  const p = pending.get(tab);
  if (p && Date.now() - p.at > PENDING_MS) { pending.delete(tab); badge(tab); return null; }
  return p || null;
}
const offerOf = (p) => ({ host: parseOrigin(p.origin).host, user: p.user, status: p.status });

// Opens the popup over the page; where the browser doesn't let us, the page says to press the button.
async function outside() {
  try { await api.action.openPopup(); return { outside: true, opened: true }; } catch { return { outside: true }; }
}
function proposed(tab) {
  const p = proposals.get(tab);
  if (p && Date.now() - p.at > PROPOSAL_MS) { proposals.delete(tab); badge(tab); return null; }
  return p || null;
}

async function values(page, m) {
  const r = await ask(api, 'fill', { id: m.id, origin: page.origin, what: m.what === 'code' ? 'code' : 'login', ...(m.also === true ? { also: true } : {}) });
  if (r.error) return { error: r.error };
  return m.what === 'code' ? { code: r.code } : { user: r.user, password: r.password };
}

const fromPage = {
  // the person opened the menu in a field
  async menu(page, m) {
    const place = placeOf(page, m);
    if (place === 'foreign') return { foreign: true, host: page.host };
    const r = await ask(api, 'logins', { origin: page.origin });
    return { host: page.host, https: page.https, ...formRisk(m.actions, page.origin, siteOf), error: r.error, logins: r.logins || [] };
  },
  // and picked a login: checked again, the page may have changed since
  async fill(page, m) {
    if (placeOf(page, m) === 'foreign') return { error: 'denied' };
    const { risk } = formRisk(m.actions, page.origin, siteOf);
    if (risk === 'plain' || (risk === 'elsewhere' && m.sure !== true)) return { error: 'denied' };
    if (!OUTSIDE) return values(page, m);
    proposals.set(page.tab, { frame: page.frame, origin: page.origin, id: String(m.id), what: m.what === 'code' ? 'code' : 'login', also: m.also === true, at: Date.now() });
    badge(page.tab);
    return outside();
  },
  // the answer to a pick in the toolbar's popup: only the frame it was made for, still at the same origin
  async picked(page, m) {
    const p = picks.get(m.nonce);
    picks.delete(m.nonce);
    if (!p || Date.now() - p.at > PICK_MS || p.tab !== page.tab || p.frame !== page.frame || p.origin !== page.origin) return { error: 'denied' };
    // the popup said what the form did when the person looked at it: worse now, no
    const { risk, to } = formRisk(m.actions, page.origin, siteOf);
    if (risk === 'plain' || (risk === 'elsewhere' && p.to !== to)) return { error: 'moved' };
    return values(page, p);
  },
  async here(page, m) {
    const list = reports.get(page.tab);
    if (!list || list.length >= 32 || !['login', 'user', 'code', 'none'].includes(m.form)) return {};
    list.push({ frame: page.frame, origin: page.origin, host: page.host, https: page.https, form: m.form,
      place: placeOf(page, m), ...formRisk(m.actions, page.origin, siteOf) });
    return {};
  },
  async unlock() { return ask(api, 'unlock'); },
  async generate() { return ask(api, 'generate'); },
  async open() { await ask(api, 'open'); return {}; },
  // a form was sent with a password the person typed (or we filled): is it worth offering to keep?
  async captured(page, m) {
    if (page.incognito || !text(m.password) || typeof m.user !== 'string' || m.user.length > 1024) return {};
    const job = consider(page, m);
    checking.set(page.tab, job);
    await job;
    if (checking.get(page.tab) === job) checking.delete(page.tab);
    return {};
  },
  // is there something to offer in this page? Only at the top, and only on the site it was typed in.
  async offer(page) {
    await checking.get(page.tab);
    const p = waiting(page.tab);
    if (!p || p.foreign || page.frame !== 0 || !sameSite(p.origin, page.origin, siteOf)) return {};
    return { offer: offerOf(p) };
  },
  async answer(page, m) {
    const p = waiting(page.tab);
    if (!p || p.foreign || page.frame !== 0 || !sameSite(p.origin, page.origin, siteOf)) return { error: 'not-found' };
    // a click a page may have stolen must not change what is kept
    if (OUTSIDE && m.act === 'save') return outside();
    return settle(page.tab, p, m.act);
  },
};

async function consider(page, m) {
  const r = await ask(api, 'check', { origin: page.origin, user: m.user, password: m.password });
  if (r.error ? r.error !== 'locked' : r.status !== 'new' && r.status !== 'changed') return;
  pending.set(page.tab, { origin: page.origin, user: m.user, password: m.password, status: r.error ? 'locked' : r.status,
    id: r.id, foreign: placeOf(page, m) === 'foreign', at: Date.now() });
  setTimeout(() => waiting(page.tab), PENDING_MS + 100);
  badge(page.tab);
}

async function settle(tab, p, act) {
  const done = () => { p.password = ''; pending.delete(tab); badge(tab); };
  if (act === 'dismiss') { done(); return {}; }
  if (act === 'never') {
    const r = await ask(api, 'never', { origin: p.origin });
    if (!r.error) done();
    return r.error ? r : { done: true };
  }
  if (act !== 'save') return { error: 'bad-request' };
  if (p.status === 'locked') {
    p.at = Date.now() + 180_000;                 // the person is typing the password in LordOS
    const u = await ask(api, 'unlock');
    p.at = Date.now();
    if (u.error) return u;
    const r = await ask(api, 'check', { origin: p.origin, user: p.user, password: p.password });
    if (r.error) return r;
    if (r.status === 'same' || r.status === 'never') { done(); return { done: true }; }
    p.status = r.status; p.id = r.id;
  }
  const r = await ask(api, 'save', { origin: p.origin, user: p.user, password: p.password, ...(p.status === 'changed' ? { id: p.id } : {}) });
  if (r.error) return r;
  done();
  return { done: true };
}

const fromPopup = {
  async state(m) {
    if (typeof m.tab !== 'number') return { error: 'bad-request' };
    const list = [];
    reports.set(m.tab, list);
    api.tabs.sendMessage(m.tab, { t: 'report' }).catch(() => {});
    await new Promise((r) => setTimeout(r, 180));
    reports.delete(m.tab);
    const hello = await ask(api, 'hello');
    const p = waiting(m.tab);
    const out = { state: hello.error ? 'unavailable' : hello.state, offer: p ? offerOf(p) : null, proposal: proposed(m.tab), frames: [] };
    // the page itself, then the frames that have a form to fill
    const frames = list.sort((a, b) => a.frame - b.frame).filter((f) => f.frame === 0 || f.form !== 'none');
    out.frames = await Promise.all(frames.slice(0, 6).map(async (f) => {
      const r = out.state === 'ready' ? await ask(api, 'logins', { origin: f.origin }) : {};
      return { ...f, logins: r.logins || [] };
    }));
    return out;
  },
  async pick(m) {
    if (typeof m.tab !== 'number' || typeof m.frame !== 'number' || !parseOrigin(m.origin)) return { error: 'bad-request' };
    const nonce = crypto.randomUUID();
    picks.set(nonce, { tab: m.tab, frame: m.frame, origin: m.origin, id: m.id, what: m.what, also: m.also === true, to: typeof m.to === 'string' ? m.to : '', at: Date.now() });
    proposals.delete(m.tab); badge(m.tab);
    try {
      const r = await api.tabs.sendMessage(m.tab, { t: 'pick', nonce, what: m.what === 'code' ? 'code' : 'login' }, { frameId: m.frame });
      return r && r.done ? { done: true } : { error: (r && r.error) || 'not-found' };
    } catch { return { error: 'not-found' }; } finally { picks.delete(nonce); }
  },
  async drop(m) { proposals.delete(m.tab); badge(m.tab); return {}; },
  async unlock() { return ask(api, 'unlock'); },
  async open() { await ask(api, 'open'); return {}; },
  async answer(m) {
    const p = waiting(m.tab);
    return p ? settle(m.tab, p, m.act) : { error: 'not-found' };
  },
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

api.tabs.onRemoved.addListener((tab) => { pending.delete(tab); checking.delete(tab); proposals.delete(tab); reports.delete(tab); });
