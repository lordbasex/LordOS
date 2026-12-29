// pwext_background_test.mjs — the extension's background (assets/browser/passwords/background.js) between pretend pages, a
// person and the stand-in for LordOS (tests/pwext/): who gets what, and everything a page or a frame can try. That an
// approval covers only what was on the screen is tried at random in pwext_approval_test.mjs.
import { browser, eq, end, ID, WWW } from './pwext/mock.mjs';
import { idOf } from './pwext/standin.mjs';

const b = await browser({ tag: 'chromium' });
const { call, page, popup } = b;
const lord = () => b.lord.state;
const ids = (r) => (r.logins || []).map((l) => `${['e1', 'e2', 'e3', 'e4'].find((e) => idOf(e) === l.id)}:${l.kind}`);
const menu = (sender = page(), actions = [], more = {}) => call({ t: 'menu', actions, ...more }, sender);
// what the person already let that address have
const allow = (origin, ...names) => { for (const e of names) lord().allowed.push([origin, idOf(e)]); };
const reset = (more) => { b.reset(more); allow(WWW, 'e1', 'e2'); };
// open the menu and press the login's button (or, without a name, the one that asks LordOS), as content.js does
const pick = async (id, { sender = page(), actions = [], later = actions, what = 'login', ...more } = {}) => {
  const r = await menu(sender, actions, { what, ...more });
  const i = (r.logins || []).findIndex((l) => l.id === idOf(id || ''));
  return call({ t: 'fill', sheet: r.sheet, button: id ? `l${i}` : 'pick', actions: later, ...more }, sender);
};

// what a page is offered: nothing is known of it until the person says so
let m = await menu();
eq('before the yes: no login, nor whether there is one', [m.logins, m.error, typeof m.sheet], [[], undefined, 'string']);
eq('and the same where there is none', (await menu(page('https://nothing.test'))).logins, []);
allow(WWW, 'e1', 'e2');
eq('after it: those, there', ids(await menu()), ['e1:exact', 'e2:exact']);
eq('and not at another address of the site', ids(await menu(page('https://shop.example.com'))), []);
eq('no secret in a list', /demo-|123456/.test(JSON.stringify(await menu())), false);
eq('nothing for a look-alike', ids(await menu(page('https://www.examp1e.com'))), []);
let asked = b.asked.length;
m = await menu(page('http://www.example.com'));
eq('without https nobody is asked anything', [m, b.asked.length - asked], [{ error: 'denied' }, 0]);
eq('nor for this computer\'s own, or a router\'s', [await menu(page('http://localhost:3000')), await menu(page('http://127.0.0.1')), await menu(page('http://192.168.1.1')), b.asked.length - asked], [{ error: 'denied' }, { error: 'denied' }, { error: 'denied' }, 0]);
eq('a port is part of the name shown', (await menu(page('https://www.example.com:8443'))).host, 'www.example.com:8443');

// filling from the page
eq('fill', await pick('e1'), { user: 'ana@example.com', password: 'demo-One-1' });
eq('code', await pick('e1', { what: 'code' }), { code: '123456' });
eq('only the ones with a code are offered for one', ids(await menu(page(), [], { what: 'code' })), ['e1:exact']);
eq('asking LordOS, and the person says no', [await pick(null), lord().asked.at(-1)], [{ error: 'cancelled' }, ['pick', WWW]]);
lord().person.pick = idOf('e3');
eq('or picks one of another address of the site', await pick(null), { user: 'ana', password: 'demo-Three-3' });
eq('for that one time', ids(await menu()), ['e1:exact', 'e2:exact']);
reset();
m = await menu();
eq('a button that wasn\'t there', await call({ t: 'fill', sheet: m.sheet, button: 'l9', what: 'login', actions: [] }, page()), { error: 'gone' });
for (const button of ['l0', 'pick']) {
  asked = lord().asked.length;
  m = await menu();
  eq(`${button}: a page's sheet in another frame`, await call({ t: 'fill', sheet: m.sheet, button, actions: [] }, page(WWW, { frameId: 3 })), { error: 'gone' });
  m = await menu();
  eq(`${button}: or at another address`, await call({ t: 'fill', sheet: m.sheet, button, actions: [] }, page('https://evil.test')), { error: 'moved' });
  m = await menu();
  await call({ t: 'fill', sheet: m.sheet, button, actions: [] }, page());
  eq(`${button}: one press for each`, await call({ t: 'fill', sheet: m.sheet, button, actions: [] }, page()), { error: 'gone' });
  eq(`${button}: no sheet, nothing`, await call({ t: 'fill', button, actions: [] }, page()), { error: 'gone' });
  eq(`${button}: and LordOS asked no more than once`, lord().asked.length - asked, button === 'pick' ? 1 : 0);
}
eq('the language\'s own names are no buttons', await call({ t: 'fill', sheet: (await menu()).sheet, button: 'constructor', what: 'login', actions: [] }, page()), { error: 'gone' });

const BAD = { 'to another site': ['https://collector.test/'], 'a harmless address in front': ['https://accounts.example.com/', 'javascript:void(0)', 'https://collector.test/'],
  'without encryption': ['http://www.example.com/'], 'more addresses than can be read': Array(70).fill('https://www.example.com/'), 'one too long': [`https://www.example.com/${'a'.repeat(9000)}`],
  'one that can\'t be read': [''], 'no list': null };
for (const [what, actions] of Object.entries(BAD)) {
  const r = await menu(page(), actions);
  eq(`${what}: no menu`, [r.logins, r.sheet, r.verdict.send], [undefined, undefined, false]);
  eq(`${what}: no fill if it turned so later`, await pick('e1', { later: actions }), { error: 'moved' });
  asked = lord().asked.length;
  eq(`${what}: nor a question`, [await pick(null, { later: actions }), lord().asked.length - asked], [{ error: 'moved' }, 0]);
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
let s;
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
got = [];
b.frames = [b.frame(0, page('https://evil.test'), { form: 'none' }), b.frame(7, inEvil, { ancestors: ['https://evil.test'], got: (r) => got.push(r) })];
lord().person.pick = idOf('e2');
s = await popup.open();
s = await popup.press(s.list[1].rows.at(-1).button);
eq('asking LordOS for one inside another site: that is said first', [s.ask, s.who, s.notes, lord().asked.filter((x) => x[0] === 'pick').length], [['confirmFill', 'www.example.com'], null, [['insideOther', 'www.example.com']], 1]);
eq('and then LordOS asks', [await popup.press('fill'), got[0]?.user], [{ done: true }, 'ana.trabajo@example.com']);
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

// the popup's own: another account, the password in LordOS's clipboard, the code
reset(); got = [];
b.frames = [b.frame(0, page(), { got: (r) => got.push(r) })];
s = await popup.open();
eq('a row for each allowed one, and the way to LordOS', s.list[0].rows.map((r) => [r.name, r.tools.map((t) => t.text)]), [['ana@example.com', ['copyUser', 'copyPassword', 'seeCode']], ['ana.trabajo@example.com', ['copyUser', 'copyPassword']], [['otherAccount'], []]]);
s = await popup.press(s.list[0].rows[0].tools[1].button);
eq('copied by LordOS, and never here', [s.say, lord().copied, JSON.stringify([s, got]).includes('demo-One')], [['copied'], 'demo-One-1', false]);
popup.close(); s = await popup.open();
s = await popup.press(s.list[0].rows[0].tools[2].button);
eq('the code, and how long it is good', [s.code, s.left, s.who], ['123456', 18, ['ana@example.com', 'Example']]);
popup.close(); s = await popup.open();
lord().person.pick = idOf('e3');
eq('another account', [await popup.press(s.list[0].rows.at(-1).button), got[0].user], [{ done: true }, 'ana']);
b.frames = [b.frame(0, page('http://www.example.com'))];
s = await popup.open();
eq('a page without https: nothing of it is known, and nothing to press', [s.list.length, s.list[0].empty, s.list[0].rows], [1, ['noPage'], []]);
popup.close();
b.frames = [b.frame(0, page())];
s = await popup.open();
eq('lock', [await popup.press(s.foot.find((x) => x.text === 'lock').button), lord().state, (await menu()).error], [{ done: true }, 'locked', 'locked']);
lord().state = 'ready';
eq('and what had been allowed is forgotten', (await menu()).logins, []);

// allowing the browser
reset(); b.kept.clear();
eq('without a key: only the way to get one', [(await menu()).error, (await popup.open()).say], ['pair', ['pairFirst']]);
eq('which is a page of its own', [await popup.press('pair'), b.tabs.at(-1)], [{ done: true }, `chrome-extension://${ID}/pair.html`]);
eq('a page can\'t ask for the digits, nor give them', [await call({ t: 'start' }, page()), await call({ t: 'code', pair: 'cd'.repeat(16), code: '482913' }, page())], [{ error: 'denied' }, { error: 'denied' }]);
const p = await b.pairing({ t: 'start' });
eq('six digits, or nothing is even sent', [await b.pairing({ t: 'code', pair: p.pair, code: '48291' }), await b.pairing({ t: 'code', pair: p.pair, code: '48291x' })], [{ error: 'bad-request' }, { error: 'bad-request' }]);
eq('the wrong ones', await b.pairing({ t: 'code', pair: p.pair, code: '000000' }), { error: 'wrong-code' });
eq('the right ones: the key is kept, and not told', [await b.pairing({ t: 'code', pair: p.pair, code: '482913' }), b.kept.get('key')], [{ done: true }, lord().key]);
eq('and it works', (await menu()).error, undefined);
b.kept.set('key', 'not a key');
eq('a key that isn\'t one', (await menu()).error, 'pair');
b.kept.set('key', lord().key);
lord().state = 'off';
eq('turned off by the person', [(await menu()).error, (await popup.open()).say], ['off', ['errOff']]);
popup.close();
reset();

// saving
// each with a press of its own, just made
const later = () => { const t = Date.now(); while (Date.now() <= t); return Date.now(); };
const type = (user, password, sender = page(), more = {}) => call({ t: 'captured', user, password, actions: [], press: later(), ...more }, sender);
const offer = async (sender = page()) => (await call({ t: 'offer' }, sender)).offer;
await type('ana@example.com', 'demo-One-1');
eq('same password: nothing to say', await offer(), undefined);
const AT = 'https://otro-lado.example.com';
lord().person.pick = idOf('e1');
const once = await pick(null, { sender: page(AT) });
await type(once.user, once.password, page(AT));
eq('filled with a yes for one time: what LordOS gave isn\'t offered back', [!!once.password, lord().allowed.some((x) => x[0] === AT), await offer(page(AT))], [true, false, undefined]);
await type(once.user, `${once.password}!`, page(AT));
eq('but another one typed over it is', !!(await offer(page(AT))), true);
await call({ t: 'dismiss', id: (await offer(page(AT))).id }, page(AT));
lord().asked.length = 0;
await type('nueva@example.com', 'x-Nueva-9');
let o = await offer();
eq('a new login, with a number of its own', [o.host, o.user, typeof o.id], ['www.example.com', 'nueva@example.com', 'string']);
eq('never the password', JSON.stringify(o).includes('x-Nueva-9'), false);
eq('after going to another host of the site', !!(await offer(page('https://home.example.com'))), true);
eq('another site isn\'t told, nor a frame, nor another tab', [await offer(page('https://evil.test')), await offer(page(WWW, { frameId: 3 })), await offer(page(WWW, { tab: { id: 2 } }))], [undefined, undefined, undefined]);
eq('no answer is taken in the page', [await call({ t: 'press', button: 'save' }, page()), await call({ t: 'answer', act: 'save' }, page())], [{ error: 'denied' }, { error: 'denied' }]);
eq('and only for the one it shows', [await call({ t: 'keep', id: 'x' }, page()), await call({ t: 'dismiss', id: 'x' }, page())], [{ error: 'moved' }, { error: 'moved' }]);
eq('nor from a frame or another site', [await call({ t: 'keep', id: o.id }, page(WWW, { frameId: 3 })), await call({ t: 'keep', id: o.id }, page('https://evil.test'))], [{ error: 'moved' }, { error: 'moved' }]);
eq('LordOS wasn\'t asked to keep anything by all that', lord().asked, []);
lord().person.save = 'new';
eq('its button takes it to LordOS', [await call({ t: 'keep', id: o.id }, page()), lord().asked.at(-1)], [{ saved: true }, ['save', WWW, 'nueva@example.com', 'x-Nueva-9']]);
eq('with the address it was typed at', lord().logins.at(-1).urls, [WWW]);
eq('and forgotten', await offer(), undefined);
await type('ana@example.com', 'demo-Changed-1');
s = await popup.open();
eq('the popup has the question too, and doesn\'t say more than the page', [s.ask, s.who, s.buttons.map((x) => x.text)], [['askSave'], ['ana@example.com', 'www.example.com'], ['notNow', 'saveMore']]);
lord().person.save = 'change';
eq('and LordOS changes it', [await popup.press('save'), lord().logins[0].password], [{ done: true }, 'demo-Changed-1']);
await type('ana@example.com', 'demo-Changed-2');
lord().person.save = null;
o = await offer();
eq('said no there: not asked again', [await call({ t: 'keep', id: o.id }, page()), await offer(), lord().logins[0].password], [{ error: 'cancelled' }, undefined, 'demo-Changed-1']);
await type('pw-plain', 'pw-plain-1', page('http://www.example.com'));
eq('nothing from a page without https', await offer(page()), undefined);
reset();

await type('x', 'y', page(WWW, { tab: { id: 1, incognito: true } }));
eq('never in a private window', await offer(), undefined);
lord().person.save = 'never';
await type('otra', 'pw-otra-1'); await popup.open(); await popup.press('save');
await type('otra', 'pw-otra-1');
eq('"never here" is kept by LordOS', await offer(), undefined);
reset();
await type('fr', 'pw-frame-1', inEvil, evil);
eq('typed in a frame of another site\'s page: not shown in a page', await offer(), undefined);
eq('but in the popup', (await popup.open()).who[0], 'fr');
await popup.press('later');

// one press is one question, for all the frames of a tab
const checks = () => b.asked.filter(([, q]) => q.op === 'check').length;
const asks = async (f) => { const n = checks(); await f(); return checks() - n; };
b.closeTab();
const pressAt = later();
later();
eq('forty frames that saw the same press: one question', await asks(async () => { for (let i = 0; i < 40; i++) await type('u', `pw-many-${i}`, page(WWW, { frameId: i }), { press: i % 2 ? 0 : pressAt }); }), 1);
eq('the frame it was made in has none left either', await asks(() => type('u', 'pw-many-x', page(WWW, { frameId: 7 }), { press: pressAt })), 0);
eq('nor another page in that tab', await asks(() => type('u', 'pw-many-y', page('https://home.example.com'), { press: 0 })), 0);
eq('another press is another question', await asks(() => type('u', 'pw-many-z')), 1);
eq('and another tab has its own', await asks(() => type('u', 'pw-many-t', page(WWW, { tab: { id: 2 } }), { press: pressAt })), 1);
eq('without a press, or one still to come: none', await asks(async () => { for (const press of [undefined, null, NaN, '1', -1, Date.now() + 60_000]) await type('u', 'pw-none', page(WWW, { tab: { id: 3 } }), { press }); }), 0);
b.closeTab();
eq('ten in a minute at most, however much is typed', await asks(async () => { for (let i = 0; i < 30; i++) await type('u', `pw-keys-${i}`); }), 10);
b.closeTab(); reset();

// what is on the screen doesn't change under the person's eyes
await type('una', 'pw-una-1');
s = await popup.open();
await type('otra', 'pw-otra-2');
lord().person.save = 'new';
eq('a new one waits', [popup.screen.who[0], await popup.press('save'), b.lord.state.logins.at(-1).user, b.lord.state.logins.at(-1).password], ['una', { done: true }, 'una', 'pw-una-1']);
eq('and then has its turn', (await popup.open()).who[0], 'otra');
const old = popup.screen.sheet;
popup.close();
await popup.open();
eq('a button of a sheet that is gone', (await popup.press('save', old)).say, ['errMoved']);
eq('keeps nothing', b.lord.state.logins.some((l) => l.user === 'otra'), false);
popup.close();
reset();

// locked, and what changes behind
b.lord.state.state = 'locked';
eq('locked: no list', await menu().then((r) => [r.error, r.logins]), ['locked', undefined]);
await type('ana@example.com', 'pw-Locked-1');
lord().refuse = true;
o = await offer();
eq('keeping it needs the vault open: LordOS asks for that first', [await call({ t: 'keep', id: o.id }, page()), lord().asked.length, !!(await offer())], [{ error: 'cancelled' }, 0, true]);
lord().refuse = false; lord().person.save = 'change';
eq('opened: and then its own question', [await call({ t: 'keep', id: o.id }, page()), lord().asked.length, lord().logins[0].password], [{ saved: true }, 1, 'pw-Locked-1']);
lord().state = 'locked';
s = await popup.open();
eq('locked: only unlocking is offered', [s.say, s.buttons.map((x) => x.text)], [['locked'], ['unlock']]);
lord().refuse = true;
eq('unlocking cancelled', (await popup.press('unlock')).say, ['errCancelled']);
popup.close(); lord().refuse = false;
await popup.open();
s = await popup.press('unlock');
eq('unlocking fills nothing: it lists, as things are now', [!!s.list, b.asked.filter(([, q]) => q.op === 'unlock').at(-1)[1].origin], [true, WWW]);
popup.close();
eq('it says which browser asks: each one opens its own vault', b.asked.filter(([, q]) => q.op === 'unlock').at(-1)[1].key, b.kept.get('key'));
reset();
lord().state = 'locked';
b.asked.length = 0;
eq('the page for linking, in one that is linked with the vault locked: it is opened, and not linked twice', [(await b.pairing({ t: 'start' })).state, b.asked.map(([, q]) => q.op)], ['ready', ['hello', 'unlock', 'hello']]);
lord().state = 'locked';
b.kept.clear();
b.asked.length = 0;
eq('in one that isn\'t: opened, and then the digits', [!!(await b.pairing({ t: 'start' })).pair, b.asked.map(([, q]) => q.op), 'key' in b.asked[1][1]], [true, ['hello', 'unlock', 'hello', 'pair'], false]);
await b.pairing({ t: 'code', pair: 'cd'.repeat(16), code: '482913' });
reset();
s = await popup.open();
b.lord.state.logins[0].user = 'somebody-else';
s = await popup.press(s.list[0].rows[0].button);
eq('a login that isn\'t the one on the list any more', s.say, ['errMoved']);
popup.close();
reset();
// it locks by itself, or the browser is taken off the list, with the sheet already on screen: what to do about it, and not "LordOS doesn't answer"
for (const [what, press] of [['a login', (x) => x.list[0].rows[0].button], ['any other', (x) => x.list[0].rows.at(-1).button], ['copying', (x) => x.list[0].rows[0].tools.find((t) => t.text === 'copyPassword').button]]) {
  for (const [state, say, button] of [['locked', 'locked', 'unlock'], ['pair', 'pairFirst', 'pairButton'], ['off', 'errOff', 'openPasswords']]) {
    s = await popup.open();
    const b0 = press(s);
    lord().state = state;
    s = await popup.press(b0);
    eq(`${what}, and since the sheet: ${state}`, [s.say, s.buttons?.map((x) => x.text)], [[say], [button]]);
    popup.close();
    reset();
  }
}

// a program that answers nonsense
for (const [what, f] of [['nothing', () => null], ['a number', () => 7], ['a list that isn\'t', () => ({ logins: 'x' })], ['a login without a kind', () => ({ state: 'allowed', logins: [{ id: 'a'.repeat(32), title: 't', user: 'u', host: 'h', code: false }] })],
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
only('pick', { login: { id: idOf('e1'), title: 't', user: 'ana@example.com', host: 'www.example.com', kind: 'insecure', code: false } });
eq('a pick that isn\'t of that site', await pick(null), { error: 'unavailable' });

const OPS = ['hello', 'unlock', 'pair', 'code', 'logins', 'pick', 'fill', 'copy', 'check', 'save', 'generate', 'open', 'lock'];
eq('one program, one version, only the closed list', b.asked.every(([name, q]) => name === 'org.lordos.passwords' && q.v === 2 && OPS.includes(q.op)), true);

// Firefox can't vouch for our menu: there a click in the page fills nothing at all
const f = await browser({ firefox: true, tag: 'firefox' });
f.lord.state.allowed.push([WWW, idOf('e1')]);
f.lord.state.person.pick = idOf('e2');
eq('LordOS\'s own question is good there too', (await f.call({ t: 'fill', sheet: (await f.call({ t: 'menu', actions: [] }, f.page())).sheet, button: 'pick', actions: [] }, f.page())).user, 'ana.trabajo@example.com');
const mg = await f.call({ t: 'menu', actions: [] }, f.page());
eq('no password for a click in the page', [await f.call({ t: 'fill', sheet: mg.sheet, button: 'l0', actions: [] }, f.page()), f.opened], [{ outside: true, opened: true }, 1]);
let gf;
f.frames = [f.frame(0, f.page(), { got: (r) => { gf = r; } })];
let sf = await f.popup.open();
eq('the popup asks about that one', [sf.ask, sf.who[0]], [['confirmFill', 'www.example.com'], 'ana@example.com']);
await f.popup.press('fill');
eq('confirmed there, it is filled', gf.password, 'demo-One-1');
eq('asked once', !!(await f.popup.open()).list, true);

// a page that takes long to say what is in it (a computer with a lot to do): it is waited for, and it isn't said that its form changed
const quiet = async () => { for (let k = 0; k < 260; k++) await new Promise((r) => setTimeout(r, 0)); };      // nothing of the one before is on its way
const slowly = async (late, own = {}) => {
  await quiet();
  gf = null;
  f.frames = [f.frame(0, f.page(), { late, got: (r) => { gf = r; }, ...own })];
  const mm = await f.call({ t: 'menu', actions: [] }, f.page());
  await f.call({ t: 'fill', sheet: mm.sheet, button: 'l0', actions: [] }, f.page());
  return f.popup.open();
};
for (const late of [2, 10, 25]) {
  sf = await slowly(late);
  eq(`late by ${late}: the question`, sf.ask, ['confirmFill', 'www.example.com']);
  await f.popup.press('fill');
  eq(`late by ${late}: and it is filled`, gf?.password, 'demo-One-1');
}
sf = await slowly(200);
eq('one that never says it: not for ever', [sf.ask, sf.say, gf], [undefined, ['errMoved'], null]);
f.popup.close();
await quiet();
f.frames = [f.frame(0, f.page(), { late: 5 }), f.frame(7, f.page(WWW, { frameId: 7 }), { late: 5 })];
eq('the list: with the frames inside it, as late', (await f.popup.open()).list.map((g) => g.head[0]), ['thisPage', 'insidePage']);
f.popup.close();
await quiet();
// the popup closed and opened again before the page answered: each form once, from both questions' answers
f.frames = [f.frame(0, f.page(), { late: 6 }), f.frame(7, f.page(WWW, { frameId: 7 }), { late: 6 })];
const first = f.popup.open();
await new Promise((r) => setTimeout(r, 0));
f.popup.close();
const second = await f.popup.open();
eq('opened again meanwhile: each form once', second.list.map((g) => g.head[0]), ['thisPage', 'insidePage']);
await first.catch(() => {});
f.popup.close();
await quiet();
const deaf = globalThis.chrome.tabs.sendMessage;
let waits = 0;
const timer = globalThis.setTimeout;
globalThis.chrome.tabs.sendMessage = async () => { throw new Error('Could not establish connection. Receiving end does not exist.'); };
globalThis.setTimeout = (g, ms, ...a) => { if (ms <= 200) waits++; return timer(g, ms, ...a); };
eq('nobody in that page: no longer than before', [(await f.popup.open()).list[0].empty, waits], [['noPage'], 1]);
globalThis.setTimeout = timer;
globalThis.chrome.tabs.sendMessage = deaf;

end('pwext-background');
