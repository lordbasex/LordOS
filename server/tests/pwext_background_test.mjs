// pwext_background_test.mjs — the extension's background (assets/browser/passwords/background.js) between pretend pages, a
// person and the stand-in for LordOS (tests/pwext/): who gets what, and everything a page or a frame can try. That an
// approval covers only what was on the screen is tried at random in pwext_approval_test.mjs.
import { browser, eq, end, ID, WWW } from './pwext/mock.mjs';

const b = await browser({ tag: 'chromium' });
const { call, page, popup } = b;
const ids = (r) => (r.logins || []).map((l) => `${l.id}:${l.kind}`);
const menu = (sender = page(), actions = [], more = {}) => call({ t: 'menu', actions, ...more }, sender);
// open the menu and press the login's button, as content.js does
const pick = async (id, { sender = page(), actions = [], later = actions, what = 'login', ...more } = {}) => {
  const r = await menu(sender, actions, { what, ...more });
  const i = (r.logins || []).findIndex((l) => l.id === id);
  return call({ t: 'fill', sheet: r.sheet, button: `l${i}`, actions: later, ...more }, sender);
};

// what a page is offered
eq('own logins, and the site\'s others apart', ids(await menu()), ['e1:exact', 'e2:exact', 'e3:site']);
eq('no secret in a list', /demo-|123456/.test(JSON.stringify(await menu())), false);
eq('nothing for a look-alike', ids(await menu(page('https://www.examp1e.com'))), []);
eq('https logins are only named on http', ids(await menu(page('http://www.example.com'))), ['e1:insecure', 'e2:insecure']);
eq('a port is part of the name shown', (await menu(page('https://www.example.com:8443'))).host, 'www.example.com:8443');

// filling from the page
eq('fill', await pick('e1'), { user: 'ana@example.com', password: 'demo-One-1' });
eq('code', await pick('e1', { what: 'code' }), { code: '123456' });
b.opened = 0;
eq('another host\'s login is a question, not a password', [await pick('e3'), b.opened], [{ outside: true, opened: true }, 1]);
eq('a login that is only named', await pick('e1', { sender: page('http://www.example.com') }), { error: 'moved' });
let m = await menu();
eq('a button that wasn\'t there', await call({ t: 'fill', sheet: m.sheet, button: 'l9', what: 'login', actions: [] }, page()), { error: 'moved' });
m = await menu();
eq('a page\'s sheet in another frame', await call({ t: 'fill', sheet: m.sheet, button: 'l0', actions: [] }, page(WWW, { frameId: 3 })), { error: 'moved' });
m = await menu();
eq('or at another address', await call({ t: 'fill', sheet: m.sheet, button: 'l0', actions: [] }, page('https://evil.test')), { error: 'moved' });
m = await menu();
await call({ t: 'fill', sheet: m.sheet, button: 'l0', actions: [] }, page());
eq('one press for each', await call({ t: 'fill', sheet: m.sheet, button: 'l0', actions: [] }, page()), { error: 'moved' });
eq('no sheet, no fill', await call({ t: 'fill', id: 'e1', button: 'l0', actions: [] }, page()), { error: 'moved' });
eq('the language\'s own names are no buttons', await call({ t: 'fill', sheet: (await menu()).sheet, button: 'constructor', what: 'login', actions: [] }, page()), { error: 'moved' });

const BAD = { 'to another site': ['https://collector.test/'], 'a harmless address in front': ['https://accounts.example.com/', 'javascript:void(0)', 'https://collector.test/'],
  'without encryption': ['http://www.example.com/'], 'more addresses than can be read': Array(70).fill('https://www.example.com/'), 'one too long': [`https://www.example.com/${'a'.repeat(9000)}`],
  'one that can\'t be read': [''], 'no list': null };
for (const [what, actions] of Object.entries(BAD)) {
  const r = await menu(page(), actions);
  eq(`${what}: no menu`, [r.logins, r.sheet, r.verdict.send], [undefined, undefined, false]);
  eq(`${what}: no fill if it turned so later`, await pick('e1', { later: actions }), { error: 'moved' });
}
eq('every place is named', (await menu(page(), ['https://collector.test/x', 'https://www.example.com/', 'https://other.test/'])).verdict.to, ['collector.test', 'other.test']);
eq('even another harmless address isn\'t what was judged', await pick('e1', { later: ['https://accounts.example.com/'] }), { error: 'moved' });

// frames
const inEvil = page(WWW, { frameId: 7 });
const evil = { ancestors: ['https://evil.test'] };
eq('framed by another site: no menu', await menu(inEvil, [], evil).then((r) => [r.verdict.place, r.logins]), ['foreign', undefined]);
eq('framed, and the frame doesn\'t say by whom', (await menu(inEvil)).logins, undefined);
eq('a frame the browser gives no number for isn\'t the page', (await menu(page(WWW, { frameId: undefined }))).logins, undefined);
eq('framed by its own site', (await pick('e1', { sender: inEvil, ancestors: ['https://example.com'] })).user, 'ana@example.com');
eq('a sandboxed frame', await menu(page('null', { url: `${WWW}/x` })), { error: 'denied' });
eq('no origin from the browser', await menu(page(undefined, { origin: undefined, url: `${WWW}/x` })), { error: 'denied' });
eq('origin and address disagree', await menu(page(WWW, { url: 'https://evil.test/' })), { error: 'denied' });
eq('another extension', await menu(page(WWW, { id: 'other' })), { error: 'denied' });
for (const t of ['sheet', 'press']) eq(`a page can't ask "${t}"`, await call({ t, tab: 1 }, page()), { error: 'denied' });
eq('nor names of the language', [await call({ t: 'constructor' }, page()), await call({ t: '__proto__' }, page()), await popup.raw({ t: 'toString' })], [{ error: 'denied' }, { error: 'denied' }, { error: 'denied' }]);
eq('a made-up number on the way back', await call({ t: 'picked', nonce: 'guess', actions: [] }, page()), { error: 'denied' });

// the popup: the list, and what it gives
let got = [];
b.frames = [b.frame(0, page('https://evil.test'), { form: 'none' }), b.frame(7, inEvil, { ancestors: ['https://evil.test'], got: (r) => got.push(r) })];
await call({ t: 'dismiss' }, page());
let s = await popup.open();                       // the question left by the pick of e3, whose page isn't there any more
eq('a pick whose page is gone', s.say, ['errMoved']);
popup.close();
s = await popup.open();
eq('the page and the frame inside it', s.list.map((g) => [g.head, g.rows.length]), [[['thisPage', 'evil.test'], 0], [['insidePage', 'www.example.com'], 3]]);
s = await popup.press(s.list[1].rows[0].button);
eq('a frame in another site is a question', [s.ask, s.notes], [['confirmFill', 'www.example.com'], [['insideOther', 'www.example.com']]]);
eq('fill', [await popup.press('fill'), got], [{ done: true }, [{ user: 'ana@example.com', password: 'demo-One-1' }]]);
got = [];
s = await popup.open();
b.frames = [b.frame(7, page('https://evil.test', { frameId: 7 }), { got: (r) => got.push(r) })];           // it navigated meanwhile
s = await popup.press(s.list[1].rows[0].button);
s = await popup.press('fill');
eq('a frame that navigated gets nothing', [s.say, got], [['errDenied'], [{ error: 'denied' }]]);
popup.close();
for (const [what, actions] of Object.entries(BAD)) {
  got = [];
  b.frames = [b.frame(0, page(), { got: (r) => got.push(r) })];
  s = await popup.open();
  const row = s.list[0].rows[0].button;
  b.frames = [b.frame(0, page(), { actions, got: (r) => got.push(r) })];
  await popup.press(row);
  eq(`${what}, turned so after the list was drawn`, got, [{ error: 'moved' }]);
  popup.close();
  s = await popup.open();
  eq(`${what}: said, and no buttons`, [!!s.list[0].note, s.list[0].rows.some((r) => r.button)], [true, false]);
  popup.close();
}

// another host of the site: two buttons that say what they do
b.frames = [b.frame(0, page(), { got: (r) => got.push(r) })];
await pick('e3'); got = [];
s = await popup.open();
eq('both hosts are named', [s.ask, s.notes], [['confirmFill', 'www.example.com'], [['otherHost', 'accounts.example.com', 'www.example.com']]]);
eq('and remembering is a button', s.buttons.map((x) => x.text), ['cancel', 'alwaysHere', 'useOnce']);
await popup.press('fill');
eq('once', [got[0].password, b.lord.state.logins[2].urls.length], ['demo-Three-3', 1]);
await pick('e3'); await popup.open(); await popup.press('always');
eq('always', [got[1].password, b.lord.state.logins[2].urls], ['demo-Three-3', ['https://accounts.example.com', WWW]]);
b.reset();

// saving
const type = (user, password, sender = page(), more = {}) => call({ t: 'captured', user, password, actions: [], ...more }, sender);
const offer = async (sender = page()) => (await call({ t: 'offer' }, sender)).offer;
await type('ana@example.com', 'demo-One-1');
eq('same password: nothing to say', await offer(), undefined);
await type('nueva@example.com', 'x-Nueva-9');
let o = await offer();
eq('a new login, with a number of its own', [o.host, o.user, typeof o.id], ['www.example.com', 'nueva@example.com', 'string']);
eq('never the password', JSON.stringify(o).includes('x-Nueva-9'), false);
eq('after going to another host of the site', !!(await offer(page('https://home.example.com'))), true);
eq('another site isn\'t told, nor a frame, nor another tab', [await offer(page('https://evil.test')), await offer(page(WWW, { frameId: 3 })), await offer(page(WWW, { tab: { id: 2 } }))], [undefined, undefined, undefined]);
eq('no answer is taken in the page', [await call({ t: 'press', button: 'save' }, page()), await call({ t: 'answer', act: 'save' }, page())], [{ error: 'denied' }, { error: 'denied' }]);
eq('its button only opens the popup', await call({ t: 'review', id: o.id }, page()), { outside: true, opened: true });
eq('and only for the one it shows', [await call({ t: 'review', id: 'x' }, page()), await call({ t: 'dismiss', id: 'x' }, page())], [{ error: 'moved' }, { error: 'moved' }]);
s = await popup.open();
eq('the question', [s.ask, s.who, s.buttons.map((x) => x.text)], [['askSave'], ['nueva@example.com', 'www.example.com'], ['never', 'notNow', 'save']]);
eq('save', await popup.press('save'), { done: true });
eq('kept for that address', b.lord.state.logins.at(-1).urls, [WWW]);
eq('and forgotten', await offer(), undefined);

await type('ana@example.com', 'demo-Changed-1');
s = await popup.open();
eq('a changed password', [s.ask, s.buttons.map((x) => x.text)], [['askUpdate'], ['notNow', 'update']]);
await popup.press('update');
eq('updated in place', b.lord.state.logins.filter((l) => l.user === 'ana@example.com').map((l) => l.password), ['demo-Changed-1']);

// the one like it belongs to another host of the site: named, and kept apart unless the person says otherwise
await type('ana', 'pw-Other-1');
s = await popup.open();
eq('the other host is named, and keeping it apart is the main button', [s.notes, s.buttons.map((x) => `${x.text}${x.main ? '*' : ''}`)], [[['otherKept', 'accounts.example.com']], ['notNow', 'updateThat', 'saveApart*']]);
await popup.press('save');
eq('kept apart', b.lord.state.logins.filter((l) => l.user === 'ana').map((l) => [l.urls[0], l.password]), [['https://accounts.example.com', 'demo-Three-3'], [WWW, 'pw-Other-1']]);
await type('ana', 'pw-Other-2', page('https://shop.example.com'));
s = await popup.open();
await popup.press('update');
eq('that one updated, when asked for by name', b.lord.state.logins.filter((l) => l.user === 'ana').map((l) => l.password).includes('pw-Other-2'), true);
eq('and LordOS was told it is another host\'s', b.asked.filter(([, q]) => q.op === 'save').at(-1)[1].other, true);
b.reset();

await type('x', 'y', page(WWW, { tab: { id: 1, incognito: true } }));
eq('never in a private window', await offer(), undefined);
await type('otra', 'pw-otra-1'); await popup.open(); await popup.press('never');
await type('otra', 'pw-otra-1');
eq('"never here" is kept by LordOS', await offer(), undefined);
b.reset();
await type('fr', 'pw-frame-1', inEvil, evil);
eq('typed in a frame of another site\'s page: not shown in a page', await offer(), undefined);
eq('but in the popup', (await popup.open()).who[0], 'fr');
await popup.press('later');

// what is on the screen doesn't change under the person's eyes
await type('una', 'pw-una-1');
s = await popup.open();
await type('otra', 'pw-otra-2');
eq('a new one waits', [popup.screen.who[0], await popup.press('save'), b.lord.state.logins.at(-1).user, b.lord.state.logins.at(-1).password], ['una', { done: true }, 'una', 'pw-una-1']);
eq('and then has its turn', (await popup.open()).who[0], 'otra');
const old = popup.screen.sheet;
popup.close();
await popup.open();
eq('a button of a sheet that is gone', (await popup.press('save', old)).say, ['errMoved']);
eq('keeps nothing', b.lord.state.logins.some((l) => l.user === 'otra'), false);
popup.close();
b.reset();

// locked, and what changes behind
b.lord.state.state = 'locked';
eq('locked: no list', await menu().then((r) => [r.error, r.logins]), ['locked', undefined]);
await type('ana@example.com', 'pw-Locked-1');
s = await popup.open();
eq('locked: only unlocking is offered', s.buttons.map((x) => x.text), ['notNow', 'unlock']);
b.lord.state.refuse = true;
eq('unlocking cancelled', (await popup.press('unlock')).say, ['errCancelled']);
popup.close();
b.lord.state.refuse = false;
await popup.open();
s = await popup.press('unlock');
eq('unlocking keeps nothing: it asks, as things are now', [s.ask, b.lord.state.logins[0].password], [['askUpdate'], 'demo-One-1']);
b.lord.state.logins[0].password = 'changed-elsewhere';
s = await popup.press('update');
eq('the entry changed since: asked again, not overwritten', [s.ask, b.lord.state.logins[0].password], [['askUpdate'], 'changed-elsewhere']);
b.lord.state.logins[0].password = 'pw-Locked-1';
eq('and nothing to do if it is the same by now', (await popup.press('update')).say, ['alreadyKept']);
popup.close();
b.reset();
s = await popup.open();
b.lord.state.logins[0].user = 'somebody-else';
s = await popup.press(s.list[0].rows[0].button);
eq('a login that isn\'t the one on the list any more', s.say, ['errMoved']);
popup.close();
b.reset();

// a program that answers nonsense
for (const [what, f] of [['nothing', () => null], ['a number', () => 7], ['a list that isn\'t', () => ({ logins: 'x' })], ['a login without a kind', () => ({ logins: [{ id: 'a', title: 't', user: 'u', host: 'h', code: false }] })],
  ['an unknown error', () => ({ error: '<b>' })], ['no program', () => { throw new Error('not found'); }]]) {
  b.native = f;
  const r = await menu();
  eq(`${what}: said as unavailable`, [r.error, r.logins], ['unavailable', undefined]);
  s = await popup.open();
  eq(`${what}: in the popup too`, s.say, ['errUnavailable']);
  popup.close();
}
const only = (op, answer) => { b.native = (q) => (q.op === op ? answer : b.lord.answer(q)); };
only('fill', { user: 'a', password: 'x'.repeat(5000) });
eq('too long a password', await pick('e1'), { error: 'unavailable' });
only('fill', { code: '1' });
eq('a code where a password was asked', await pick('e1'), { error: 'unavailable' });
for (const match of [undefined, {}, { id: 'e1', user: 'otro', host: 'www.example.com', kind: 'exact', rev: 'r' }, { id: 'e1', user: 'ana@example.com', host: 'www.example.com', kind: 'insecure', rev: 'r' }, { id: 'e1', user: 'ana@example.com', host: 'www.example.com', kind: 'exact' }]) {
  only('check', { status: 'changed', match });
  await type('ana@example.com', 'pw-1');
  eq(`a change that doesn't say of what (${JSON.stringify(match)})`, await offer(), undefined);
}

const OPS = ['hello', 'logins', 'fill', 'unlock', 'check', 'save', 'never', 'generate', 'open'];
eq('one program, one version, only the closed list', b.asked.every(([name, q]) => name === 'org.lordos.passwords' && q.v === 1 && OPS.includes(q.op)), true);

// Firefox can't vouch for our menu: there a click in the page fills nothing at all
const f = await browser({ firefox: true, tag: 'firefox' });
const mf = await f.call({ t: 'menu', actions: [] }, f.page());
eq('no password for a click in the page', [await f.call({ t: 'fill', sheet: mf.sheet, button: 'l0', actions: [] }, f.page()), f.opened], [{ outside: true, opened: true }, 1]);
let gf;
f.frames = [f.frame(0, f.page(), { got: (r) => { gf = r; } })];
const sf = await f.popup.open();
eq('the popup asks about that one', [sf.ask, sf.who[0]], [['confirmFill', 'www.example.com'], 'ana@example.com']);
await f.popup.press('fill');
eq('confirmed there, it is filled', gf.password, 'demo-One-1');
eq('asked once', !!(await f.popup.open()).list, true);

end('pwext-background');
