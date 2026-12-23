// pwext_background_test.mjs — the extension's background (assets/browser/passwords/background.js) between pretend pages and
// the stand-in for LordOS (tests/pwext/standin.mjs): who gets what, and everything a page or a frame can try.
import { standin, siteOf, DEMO } from './pwext/standin.mjs';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${what}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`); } };

const ID = 'extension-id';
let lord = standin({ logins: structuredClone(DEMO) });
let native = (q) => lord.answer(q);
const asked = [];
let onMessage, frames = [];
globalThis.chrome = {
  runtime: {
    id: ID, getURL: (p) => `chrome-extension://${ID}/${p}`,
    onMessage: { addListener: (f) => { onMessage = f; } },
    sendNativeMessage: async (name, q) => { asked.push([name, q]); return structuredClone(native(structuredClone(q))); },
  },
  publicSuffix: { getDomain: (h) => siteOf(h) || undefined },
  action: { setBadgeText: async () => {} },
  tabs: {
    onRemoved: { addListener: () => {} },
    sendMessage: async (tab, m, o) => { let r; for (const f of frames) if (!o || o.frameId === f.frame) r = (await f.on(m)) ?? r; return r; },
  },
};
await import('../../assets/browser/passwords/background.js');

const call = (m, sender) => new Promise((ok) => { onMessage(m, sender, ok); });
const page = (origin, more = {}) => ({ id: ID, origin, url: `${origin}/login`, frameId: 0, tab: { id: 1, incognito: false }, ...more });
const popup = { id: ID, url: `chrome-extension://${ID}/popup.html`, origin: `chrome-extension://${ID}` };
const WWW = 'https://www.example.com';
const ids = (r) => (r.logins || []).map((l) => `${l.id}:${l.kind}`);

// what a page is offered
eq('own logins, and the site\'s others apart', ids(await call({ t: 'menu', actions: [] }, page(WWW))), ['e1:exact', 'e2:exact', 'e3:site']);
eq('no secret in a list', /demo-|123456/.test(JSON.stringify(await call({ t: 'menu', actions: [] }, page(WWW)))), false);
eq('nothing for a look-alike', ids(await call({ t: 'menu', actions: [] }, page('https://www.examp1e.com'))), []);
eq('https logins are only named on http', ids(await call({ t: 'menu', actions: [] }, page('http://www.example.com'))), ['e1:insecure', 'e2:insecure']);

// filling: a click in a page gets a login of that very address, or a question in the popup
const fill = (more, sender = page(WWW)) => call({ t: 'fill', id: 'e1', kind: 'exact', what: 'login', actions: [], ...more }, sender);
let opened = 0;
chrome.action.openPopup = async () => { opened++; };
eq('fill', await fill({}), { user: 'ana@example.com', password: 'demo-One-1' });
eq('code', await fill({ what: 'code' }), { code: '123456' });
eq('another site\'s login', await fill({}, page('https://evil.test')), { error: 'mismatch' });
eq('https login on http', await fill({}, page('http://www.example.com')), { error: 'mismatch' });
eq('an address the page claims is not read', await fill({ origin: WWW }, page('https://evil.test')), { error: 'mismatch' });
eq('a login of another host passed off as this one\'s', await fill({ id: 'e3' }), { error: 'mismatch' });
eq('…said as it is: a question, no password', [await fill({ id: 'e3', kind: 'site' }), opened], [{ outside: true, opened: true }, 1]);
const BAD = { 'to another site': ['https://collector.test/'], 'a harmless address in front': ['https://accounts.example.com/', 'javascript:void(0)', 'https://collector.test/'],
  'without encryption': ['http://www.example.com/'], 'more addresses than can be read': Array(70).fill('https://www.example.com/'), 'one too long': [`https://www.example.com/${'a'.repeat(9000)}`],
  'one that can\'t be read': [''], 'no list': undefined };
for (const [what, actions] of Object.entries(BAD)) {
  opened = 0;
  eq(`${what}: no fill, whatever is said with it`, await fill({ actions, sure: true, also: true }), { error: 'denied' });
  eq(`${what}: no question either`, [await fill({ id: 'e3', kind: 'site', actions }), opened], [{ error: 'denied' }, 0]);
  eq(`${what}: no list`, (await call({ t: 'menu', actions }, page(WWW))).logins, undefined);
}
eq('every place is named', (await call({ t: 'menu', actions: ['https://collector.test/x', 'https://www.example.com/', 'https://other.test/'] }, page(WWW))).verdict.to, ['collector.test', 'other.test']);
eq('an odd id never reaches LordOS', [await fill({ id: '../e1' }), await fill({ id: { a: 1 } }), await fill({ id: { a: 1 }, kind: 'site' })], [{ error: 'bad-request' }, { error: 'bad-request' }, { error: 'bad-request' }]);

// frames
const inEvil = page(WWW, { frameId: 7 });
eq('framed by another site: no list', await call({ t: 'menu', actions: [], ancestors: ['https://evil.test'] }, inEvil).then((r) => [r.verdict.place, r.logins]), ['foreign', undefined]);
eq('framed by another site: no fill', await call({ t: 'fill', id: 'e1', kind: 'exact', what: 'login', actions: [], ancestors: ['https://evil.test'] }, inEvil), { error: 'denied' });
eq('framed, and the frame doesn\'t say by whom', await call({ t: 'fill', id: 'e1', kind: 'exact', what: 'login', actions: [] }, inEvil), { error: 'denied' });
eq('a frame the browser gives no number for isn\'t the page', await fill({}, page(WWW, { frameId: undefined })), { error: 'denied' });
eq('framed by its own site', (await call({ t: 'fill', id: 'e1', kind: 'exact', what: 'login', actions: [], ancestors: ['https://example.com'] }, inEvil)).user, 'ana@example.com');
eq('a sandboxed frame', await call({ t: 'menu', actions: [] }, page('null', { url: `${WWW}/x` })), { error: 'denied' });
eq('no origin from the browser', await call({ t: 'menu', actions: [] }, page(undefined, { url: `${WWW}/x` })), { error: 'denied' });
eq('origin and address disagree', await call({ t: 'menu', actions: [] }, page(WWW, { url: 'https://evil.test/' })), { error: 'denied' });
eq('another extension', await call({ t: 'menu', actions: [] }, page(WWW, { id: 'other' })), { error: 'denied' });

// the popup's own requests are only the popup's
for (const t of ['state', 'pick']) eq(`a page can't ask "${t}"`, await call({ t, tab: 1, frame: 0, origin: WWW, id: 'e1' }, page(WWW)), { error: 'denied' });
eq('nor names of the language', [await call({ t: 'constructor' }, page(WWW)), await call({ t: '__proto__' }, page(WWW)), await call({ t: 'toString' }, popup)], [{ error: 'denied' }, { error: 'denied' }, { error: 'denied' }]);
eq('a made-up pick', await call({ t: 'picked', nonce: 'guess' }, page(WWW)), { error: 'denied' });

// the popup fills a frame inside another site, and only that frame
const got = [];
const frameOf = (frame, sender, form, ancestors) => ({ frame, on: async (m) => {
  if (m.t === 'report') { await call({ t: 'here', form, actions: [], ancestors }, sender); return undefined; }
  got.push([frame, await call({ t: 'picked', nonce: m.nonce, actions: [] }, sender)]);
  return { done: true };
} });
frames = [frameOf(0, page('https://evil.test'), 'none'), frameOf(7, inEvil, 'login', ['https://evil.test'])];
const st = await call({ t: 'state', tab: 1 }, popup);
eq('the popup sees both', st.frames.map((f) => [f.host, f.verdict.place, f.logins.length]), [['evil.test', 'top', 0], ['www.example.com', 'foreign', 3]]);
eq('pick', await call({ t: 'pick', tab: 1, frame: 7, origin: WWW, id: 'e1', what: 'login', how: 'exact' }, popup), { done: true });
eq('only the frame got it', got.map(([f, r]) => [f, r.password]), [[7, 'demo-One-1']]);
got.length = 0;
frames = [frameOf(7, page('https://evil.test', { frameId: 7 }), 'login')];       // it navigated meanwhile
await call({ t: 'pick', tab: 1, frame: 7, origin: WWW, id: 'e1', what: 'login', how: 'exact' }, popup);
eq('a frame that navigated gets nothing', got[0][1], { error: 'denied' });
let stolen;
frames = [{ frame: 0, on: async (m) => { stolen = await call({ t: 'picked', nonce: m.nonce, actions: [] }, page('https://evil.test', { frameId: 3 })); return { done: true }; } }];
await call({ t: 'pick', tab: 1, frame: 0, origin: WWW, id: 'e1', what: 'login', how: 'exact' }, popup);
eq('another frame with the right number', stolen, { error: 'denied' });

let late;
for (const [what, actions] of Object.entries(BAD)) {
  frames = [{ frame: 0, on: async (m) => { late = await call({ t: 'picked', nonce: m.nonce, actions }, page(WWW)); return { done: true }; } }];
  await call({ t: 'pick', tab: 1, frame: 0, origin: WWW, id: 'e1', what: 'login', how: 'exact' }, popup);
  eq(`${what}, found out after the popup's yes`, late, { error: 'moved' });
}
eq('the popup says how, or nothing happens', await call({ t: 'pick', tab: 1, frame: 0, origin: WWW, id: 'e1', what: 'login' }, popup), { error: 'bad-request' });
const viaPopup = async (id, how) => {
  let r;
  frames = [{ frame: 0, on: async (m) => { r = await call({ t: 'picked', nonce: m.nonce, actions: [] }, page(WWW)); return { done: true }; } }];
  await call({ t: 'pick', tab: 1, frame: 0, origin: WWW, id, what: 'login', how }, popup);
  return r;
};
eq('another host\'s login needs its own words', await viaPopup('e3', 'exact'), { error: 'mismatch' });
eq('once', (await viaPopup('e3', 'once')).password, 'demo-Three-3');
eq('and once is once', ids(await call({ t: 'menu', actions: [] }, page(WWW))).includes('e3:site'), true);

// saving
const cap = (user, password, sender = page(WWW), more = {}) => call({ t: 'captured', user, password, ...more }, sender);
const offer = (sender = page(WWW)) => call({ t: 'offer' }, sender);
await cap('ana@example.com', 'demo-One-1');
eq('same password: nothing to say', await offer(), {});
await cap('nueva@example.com', 'x-Nueva-9');
eq('a new login', await offer(), { offer: { host: 'www.example.com', user: 'nueva@example.com', status: 'new' } });
eq('after going to another host of the site', !!(await offer(page('https://home.example.com'))).offer, true);
eq('another site isn\'t told', await offer(page('https://evil.test')), {});
eq('nor can it answer', await call({ t: 'review' }, page('https://evil.test')), { error: 'not-found' });
eq('nor a frame', await offer(page(WWW, { frameId: 3 })), {});
eq('no answer is taken in the page', [await call({ t: 'answer', act: 'save' }, page(WWW)), await call({ t: 'answer', act: 'never' }, page(WWW))], [{ error: 'denied' }, { error: 'denied' }]);
eq('its button only opens the popup', await call({ t: 'review' }, page(WWW)), { outside: true, opened: true });
eq('nor another tab', await offer(page(WWW, { tab: { id: 2 } })), {});
eq('save', await call({ t: 'answer', tab: 1, act: 'save' }, popup), { done: true });
eq('saved for that address', lord.state.logins.at(-1).urls, [WWW]);
eq('and forgotten', await offer(), {});
await cap('ana@example.com', 'demo-Changed-1');
eq('a changed password', (await offer()).offer.status, 'changed');
await call({ t: 'answer', tab: 1, act: 'save' }, popup);
eq('updated in place', lord.state.logins.filter((l) => l.user === 'ana@example.com').map((l) => l.password), ['demo-Changed-1']);
await cap('x', 'y', page(WWW, { tab: { id: 1, incognito: true } }));
eq('never in a private window', await offer(), {});
await cap('otra', 'pw-otra-1');
await call({ t: 'answer', tab: 1, act: 'never' }, popup);
await cap('otra', 'pw-otra-1');
eq('"never here" is kept by LordOS', await offer(), {});
lord.state.never.length = 0;
await cap('fr', 'pw-frame-1', inEvil, { ancestors: ['https://evil.test'] });
eq('typed in a frame of another site\'s page: not shown in a page', await offer(), {});
frames = [];
eq('but in the popup', (await call({ t: 'state', tab: 1 }, popup)).offer.user, 'fr');
await call({ t: 'answer', tab: 1, act: 'dismiss' }, popup);

// locked
lord.state.state = 'locked';
eq('locked: no list', (await call({ t: 'menu', actions: [] }, page(WWW))).error, 'locked');
eq('locked: no fill', await fill({}), { error: 'locked' });
await cap('despues', 'pw-Locked-1');
eq('locked: offered with a word about it', (await offer()).offer.status, 'locked');
lord.state.refuse = true;
eq('unlocking cancelled', await call({ t: 'answer', tab: 1, act: 'save' }, popup), { error: 'cancelled' });
lord.state.refuse = false;
eq('unlock and save', await call({ t: 'answer', tab: 1, act: 'save' }, popup), { done: true });
eq('kept', lord.state.logins.at(-1).user, 'despues');

// "Always Here"
await viaPopup('e3', 'always');
eq('remembered as its own', ids(await call({ t: 'menu', actions: [] }, page(WWW))).includes('e3:exact'), true);
eq('for that host alone', ids(await call({ t: 'menu', actions: [] }, page('https://shop.example.com'))).includes('e3:site'), true);

// a program that answers nonsense
for (const [what, f] of [['nothing', () => null], ['a number', () => 7], ['a list that isn\'t', () => ({ logins: 'x' })], ['a login without a kind', () => ({ logins: [{ id: 'a', title: 't', user: 'u', host: 'h', code: false }] })],
  ['an unknown error', () => ({ error: '<b>' })], ['no program', () => { throw new Error('not found'); }]]) {
  native = f;
  const r = await call({ t: 'menu', actions: [] }, page(WWW));
  eq(`${what}: said as unavailable`, [r.error, r.logins], ['unavailable', []]);
}
native = () => ({ user: 'a', password: 'x'.repeat(5000) });
eq('too long a password', await fill({}), { error: 'unavailable' });

// Firefox can't vouch for our menu: there a click in the page fills nothing at all
native = (q) => lord.answer(q);
lord = standin({ logins: structuredClone(DEMO) });
chrome.runtime.getBrowserInfo = async () => ({ name: 'Firefox' });
opened = 0;
await import('../../assets/browser/passwords/background.js?firefox');
eq('no password for a click in the page', [await fill({}), opened], [{ outside: true, opened: true }, 1]);
frames = [{ frame: 0, on: async () => { await call({ t: 'here', form: 'login', actions: [] }, page(WWW)); } }];
const pop = await call({ t: 'state', tab: 1 }, popup);
eq('the popup knows what was picked, and nothing about remembering', [pop.proposal.ask, pop.proposal.id, pop.proposal.origin, 'also' in pop.proposal, 'how' in pop.proposal], ['fill', 'e1', WWW, false, false]);
eq('confirmed there, it is filled', (await viaPopup('e1', 'exact')).password, 'demo-One-1');
frames = [];
eq('once', (await call({ t: 'state', tab: 1 }, popup)).proposal, null);
chrome.action.openPopup = async () => { throw new Error('no'); };
eq('a browser that doesn\'t let us open it', await fill({}), { outside: true });

const OPS = ['hello', 'logins', 'fill', 'unlock', 'check', 'save', 'never', 'generate', 'open'];
eq('one program, one version, only the closed list', asked.every(([name, q]) => name === 'org.lordos.passwords' && q.v === 1 && OPS.includes(q.op)), true);

console.log(`${bad ? '✗' : '✓'} pwext-background: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
