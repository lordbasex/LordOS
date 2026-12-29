// macwifi_model_test.mjs — when Broadcom's Wi-Fi driver is offered and what the question says (sdk/macwifimodel.js)
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { macWifiState, shouldAsk, questionLines, prepareLines, outcome, progressOf, cardOf, asksFirst, PANELS } from '../../sdk/macwifimodel.js';

const mac = macWifiState({ match: true, model: 'MacBookPro11,1', chip: 'BCM4360', installed: false, active: false, store: true });
assert.equal(shouldAsk(mac, undefined, true), true);
assert.equal(shouldAsk(mac, { asked: true }, true), false, 'an answer is remembered');
assert.equal(shouldAsk(mac, {}, false), false, 'an account without administration isn\'t asked');
assert.equal(shouldAsk({ ...mac, installed: true }, {}, true), false);
for (const raw of [null, undefined, 'x', {}, { match: 'yes' }, { match: 1 }]) assert.equal(shouldAsk(macWifiState(raw), {}, true), false, 'any other computer');

assert(!questionLines(mac).includes('shell.macwifi.free'), 'no free driver works on the BCM4360');
assert(questionLines({ ...mac, chip: 'BCM4331' }).includes('shell.macwifi.free'));
assert(questionLines({ ...mac, store: false }).includes('shell.macwifi.online'));
for (const k of ['shell.macwifi.closed', 'shell.macwifi.flaws', 'shell.macwifi.remove']) assert(questionLines(mac).includes(k), `the question always says ${k}`);

assert.equal(outcome('macwifi.ready', true), 'ready');
assert.equal(outcome('macwifi.restart', false), 'restart');
assert.equal(outcome('macwifi.restart', true), 'install', 'a live session forgets it when it restarts');

let p = 0;
for (const l of ['progress download 10 10', 'progress unpack 1 20', 'progress unpack 20 20', 'x', 'progress configure 1 20', 'progress configure 20 20']) { const n = progressOf(l, p); assert(n >= p && n < 1); p = n; }
assert.equal(progressOf('progress unpack 1 0', 0.3), 0.3);
// The card: what it says and offers, by what there is for the kernel in use. Never "Restart" when a restart changes nothing.
const RUN = '6.12.140+deb13-amd64', OLD = '6.12.122+deb13-amd64';
const card = (o, built, why, gone) => {
  const st = macWifiState({ match: true, model: 'MacBookPro8,2', chip: 'BCM4331', installed: true, headers: true, built: built.includes(RUN), ...o },
    { running: RUN, kernels: [OLD, RUN], drivers: [{ id: 'v4l2loopback', built: [RUN] }, ...(o.installed === false ? [] : [{ id: 'broadcom-sta', built, why: why === undefined ? {} : { [RUN]: why } }])] }, gone);
  const c = cardOf(st);
  return [c.lines.map((l) => l.replace('shell.', '')).join(' '), c.act, c.remove, c.vars.kernel, c.vars.old];
};
assert.deepEqual(card({ installed: false }, []), ['macwifi.what', 'install', false, '6.12.140', '']);
assert.deepEqual(card({ installed: false }, [], undefined, true), ['macwifi.what macwifi.updateFirst', '', false, '6.12.140', ''], 'the kernel in use is no longer in Debian: first update and restart');
assert.deepEqual(card({ installed: false, store: true }, [], undefined, true).slice(0, 2), ['macwifi.what', 'install'], 'unless its packages are on this disk');
assert.deepEqual(card({ active: true }, [RUN]), ['macwifi.inUse', '', true, '6.12.140', '']);
assert.deepEqual(card({}, [OLD, RUN]), ['macwifi.restart', '', true, '6.12.140', '6.12.122'], 'built, not in use yet');
assert.deepEqual(card({}, [OLD], 'build'), ['drivers.now', '', true, '6.12.140', '6.12.122'], 'left out of this kernel: which one to start');
assert.deepEqual(card({}, [OLD], 'no')[0], 'drivers.now');
assert.deepEqual(card({}, [], 'build').slice(0, 3), ['drivers.nowhere', '', true]);
assert.deepEqual(card({}, [OLD], 'again').slice(0, 3), ['macwifi.notBuiltBut', 'rebuild', true], 'it was cut short: it can be built again');
assert.deepEqual(card({}, [], '').slice(0, 3), ['macwifi.notBuilt', 'rebuild', true], 'installed without its module');
assert.deepEqual(card({ headers: false }, [OLD], 'again').slice(0, 3), ['macwifi.notBuiltBut', 'prepare', true], 'a package has to be installed for it: that is asked');
assert.deepEqual(card({ headers: undefined }, [], '').slice(0, 3), ['macwifi.notBuilt', 'prepare', true], 'also when it isn\'t known');
assert.deepEqual(card({ headers: false }, [], '', true).slice(0, 3), ['macwifi.notBuilt macwifi.updateFirst', '', true], 'and Debian no longer has it: first update and restart');
assert.deepEqual(card({ unfinished: true }, [OLD], 'again').slice(0, 3), ['macwifi.notBuiltBut', 'prepare', true], 'its installation was cut short: finishing it may install packages, so it is asked');
assert.deepEqual(card({ unfinished: true, headers: false }, [], '', true).slice(0, 3), ['macwifi.notBuilt macwifi.updateFirst', '', true]);
assert.deepEqual(card({ unfinished: true, active: true, built: true }, [RUN]).slice(0, 2), ['macwifi.inUse', ''], 'nothing is asked when it works');
assert.deepEqual(prepareLines({ headers: true, unfinished: true, store: true }), ['shell.macwifi.finishWhat', 'shell.macwifi.offline'], 'what is installed then, and from where');
assert.deepEqual(prepareLines({ headers: false, unfinished: true, store: false }), ['shell.macwifi.finishWhat', 'shell.macwifi.finishOnline']);
assert.equal(prepareLines({ headers: false, unfinished: false, store: true })[0], 'shell.macwifi.prepareWhat');
assert.deepEqual(card({}, [], '', true).slice(0, 3), ['macwifi.notBuilt', 'rebuild', true], 'no matter, when it is there');
assert.deepEqual([prepareLines({ store: true })[1], prepareLines({ store: false })[1]], ['shell.macwifi.offline', 'shell.macwifi.online'], 'and it says whether it needs the Internet');
assert.deepEqual([{ code: 'macwifi.askFirst' }, { code: 'macwifi.needsInternet' }, new Error('macwifi.askFirst'), null].map(asksFirst), [true, false, false, false], 'root would have to install something: that is asked');
const ui = fs.readFileSync(new URL('../../sdk/macwifi.jsx', import.meta.url), 'utf8');
assert.deepEqual([...ui.matchAll(/'mac-wifi-driver', ('\w+')/g)].map((m) => m[1]), ["'install'", "'build'"], 'the two words, each in one place');
assert.equal([...ui.matchAll(/onOk=\{install\}|onOk=\{build\}|: (build|install)\} \/>/g)].map((m) => m[0]).join(' '), 'onOk={install} onOk={install} : build} />', '"install" only from a question, "build" from the button that doesn\'t ask');
assert.equal(shouldAsk({ ...mac, gone: true }, {}, true), false, 'nothing is asked that can\'t be done yet');

// every text these can show is in the English catalog, with the variables that are given
const en = JSON.parse(fs.readFileSync(new URL('../../assets/locales/en/shell.json', import.meta.url), 'utf8'));
const keys = new Set(Object.values(PANELS).flat().filter(Boolean));
for (const chip of ['BCM4331', 'BCM4360']) for (const store of [true, false]) [...questionLines({ chip, store }), ...prepareLines({ store }), ...prepareLines({ store, unfinished: true }), 'shell.macwifi.prepareTitle'].forEach((k) => keys.add(k));
for (const o of [{ installed: false }, { active: true }, {}]) for (const b of [[], [OLD], [RUN], [OLD, RUN]]) for (const w of ['build', 'no', 'again', '']) for (const g of [false, true]) card(o, b, w, g)[0].split(' ').forEach((k) => keys.add(`shell.${k}`));
assert(keys.has('shell.macwifi.removedDetail') && keys.size >= 24, `${keys.size}`);
for (const k of keys) {
  assert(typeof en[k.slice(6)] === 'string', `${k} is in the catalog`);
  for (const [, v] of en[k.slice(6)].matchAll(/\{(\w+)\}/g)) assert(['model', 'chip', 'kernel', 'old', 'page'].includes(v), `${k}: {${v}}`);
}

// the errors the root action says: each code in pkg.c, and each reason, has its text
const err = JSON.parse(fs.readFileSync(new URL('../../assets/locales/en/errors.json', import.meta.url), 'utf8'));
const src = fs.readFileSync(new URL('../src/pkg/pkg.c', import.meta.url), 'utf8');
const codes = new Set([...src.matchAll(/(?:admin_err\(|lerr_set\(out, on, |\? |: )"(macwifi\.\w+)"/g)].map((m) => m[1]).concat('macwifi.notHere', 'macwifi.watched'));
for (const c of codes) if (!['macwifi.ready', 'macwifi.restart'].includes(c)) assert(typeof err[c] === 'string', c);
assert(codes.has('macwifi.notUndone') && codes.has('macwifi.kernelGone') && codes.size >= 15, `${[...codes]}`);
assert(!/isn't available|There is no version/.test(en['drivers.nextAgain'] + en['drivers.nowAgain'] + en['drivers.nowhereAgain'] + err['macwifi.buildCut'] + err['macwifi.diskFull']), 'a build cut short isn\'t a driver that doesn\'t exist');
console.log('macwifi model: ok');
