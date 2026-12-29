// mock.mjs — a browser with one tab, pretend pages and a person, around the extension's real background.js, for the node
// tests. LordOS is standin.mjs.
import { standin, siteOf, DEMO, KEY } from './standin.mjs';

export const ID = 'extension-id';
export const WWW = 'https://www.example.com';
export const POPUP = `chrome-extension://${ID}/popup.html`;
export const PAIR = `chrome-extension://${ID}/pair.html`;

// the extension's own database, as much of it as key.js uses
const later = (r) => { queueMicrotask(() => r.onsuccess?.()); return r; };
function database(kept) {
  const store = { get: (k) => ({ result: kept.get(k) }), put: (v, k) => { kept.set(k, v); return {}; } };
  const db = { createObjectStore() {}, close() {}, transaction() { const t = { objectStore: () => store }; queueMicrotask(() => t.oncomplete?.()); return t; } };
  return { open: () => later({ result: db }) };
}

export async function browser({ firefox = false, tag = '', clock = null } = {}) {
  const b = { lord: standin({ logins: structuredClone(DEMO) }), asked: [], frames: [], opened: 0, native: null };
  b.kept = new Map([['key', KEY]]);
  Object.defineProperty(globalThis, 'indexedDB', { value: database(b.kept), configurable: true });
  b.tabs = [];
  b.reset = (more = {}) => { b.lord = standin({ logins: structuredClone(DEMO), ...more }); };
  let onMessage, onConnect, onRemoved;
  globalThis.chrome = {
    runtime: {
      id: ID, getURL: (p) => `chrome-extension://${ID}/${p}`,
      onMessage: { addListener: (f) => { onMessage = f; } },
      onConnect: { addListener: (f) => { onConnect = f; } },
      sendNativeMessage: async (name, q) => { b.asked.push([name, structuredClone(q)]); return structuredClone((b.native || ((x) => b.lord.answer(x)))(structuredClone(q))); },
      ...(firefox ? { getBrowserInfo: async () => ({ name: 'Firefox' }) } : {}),
    },
    publicSuffix: { getDomain: (h) => siteOf(h) || undefined },
    action: { setBadgeText: async () => {}, openPopup: async () => { b.opened++; } },
    tabs: {
      create: async ({ url }) => { b.tabs.push(url); },
      onRemoved: { addListener: (f) => { onRemoved = f; } },
      sendMessage: async (tab, m, o) => { let r; for (const f of b.frames) if (!o || o.frameId === f.frame) r = (await f.on(m)) ?? r; return r; },
    },
  };
  // the waits of the extension's (180 ms for the frames) are none here; its long ones never come
  const real = globalThis.setTimeout;
  globalThis.setTimeout = (f, ms, ...a) => (ms <= 200 ? real(f, 0, ...a) : real(() => {}, 0));
  if (clock) Date.now = () => clock.now;
  await import(`../../../assets/browser/passwords/background.js?${tag}`);

  b.call = (m, sender) => new Promise((ok) => { onMessage(m, sender, ok); });
  b.pairing = (m) => b.call(m, { id: ID, url: PAIR, origin: `chrome-extension://${ID}`, tab: { id: 9 } });
  b.page = (origin = WWW, more = {}) => ({ id: ID, origin, url: `${origin}/login`, frameId: 0, tab: { id: 1, incognito: false }, ...more });
  b.closeTab = () => onRemoved(1);
  // a frame with a form in it, as content.js answers
  b.frame = (frame, page, { form = 'login', actions = [], ancestors, late = 0, got = () => {} } = {}) => ({ frame, on: async (m) => {
    // late: so many waits of the extension's after it was asked (nobody waits for its answer: the browser says it was given)
    if (m.t === 'report' && late) { (async () => { for (let k = 0; k < late; k++) await new Promise((r) => setTimeout(r, 0)); await b.call({ t: 'here', form, actions, ancestors }, page); })(); return undefined; }
    if (m.t === 'report') { await b.call({ t: 'here', form, actions, ancestors }, page); return undefined; }
    const r = await b.call({ t: 'picked', nonce: m.nonce, actions, ancestors }, page);
    got(r);
    return r.error ? { error: r.error } : { done: true };
  } });

  // the popup, as popup.js: it holds a port, draws what comes and sends back the sheet's number and a button's name
  let port = null;
  const from = { id: ID, url: POPUP, origin: `chrome-extension://${ID}` };
  b.popup = {
    screen: null,
    async open() {
      const gone = [];
      port = { name: 'popup:1', sender: from, onDisconnect: { addListener: (f) => gone.push(f) }, disconnect: () => gone.forEach((f) => f()) };
      onConnect(port);
      b.popup.screen = await b.call({ t: 'sheet', tab: 1 }, from);
      return b.popup.screen;
    },
    async press(button, sheet = b.popup.screen?.sheet) {
      const r = await b.call({ t: 'press', tab: 1, sheet, button }, from);
      b.popup.screen = r;
      if (r.done) b.popup.close();
      return r;
    },
    close() { port?.disconnect(); port = null; b.popup.screen = null; },
    get up() { return !!port; },
    raw: (m) => b.call(m, from),
  };
  return b;
}

let n = 0, bad = 0;
export const eq = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; if (bad < 40) console.log(`✗ ${what}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`); } };
export const end = (name) => { console.log(`${bad ? '✗' : '✓'} ${name}: ${n - bad}/${n}`); process.exit(bad ? 1 : 0); };
