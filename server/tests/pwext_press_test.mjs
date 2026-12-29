// pwext_press_test.mjs — the extension's real content.js in a made-up document: a page may send its form as often as it likes, and
// LordOS is asked only when the person pressed something, once for each press.
import { readFileSync } from 'node:fs';
import vm from 'node:vm';
import { eq, end } from './pwext/mock.mjs';

const code = readFileSync(new URL('../../assets/browser/passwords/content.js', import.meta.url), 'utf8');

function frame() {
  const on = {}, sent = [], t = { now: 100_000 };
  class HTMLDocument {} class HTMLInputElement { get value() { return this.v; } set value(v) { this.v = v; } } class HTMLFormElement {}
  const document = Object.assign(new HTMLDocument(), { readyState: 'loading' });
  const form = new HTMLFormElement();
  const password = Object.assign(new HTMLInputElement(), { value: '', form }), user = Object.assign(new HTMLInputElement(), { value: 'ana', form });
  const group = { kind: 'login', form, user, password, code: null, fresh: [] };
  const navigator = { userActivation: { isActive: false } };
  const w = {
    document, HTMLDocument, HTMLInputElement, HTMLFormElement, navigator, location: { host: 'www.example.com' }, URL,
    performance: { now: () => t.now }, Date: { now: () => 1_000_000 + t.now }, setTimeout: () => 0, clearTimeout() {}, setInterval: () => 0, clearInterval() {},
    addEventListener: (k, f) => { (on[k] ||= []).push(f); },
    chrome: { runtime: { id: 'x', sendMessage: async (m) => { sent.push(m); return {}; }, onMessage: { addListener() {} } } },
    lordosPw: { msg: (k) => k, find: () => [group], visible: () => true, uncovered: () => false, raw: { actions: () => [], active: () => null, shown: () => true, closest: () => null } },
  };
  w.window = w; w.top = w; w.globalThis = w;
  vm.runInNewContext(code, w);
  const fire = (k, e) => { for (const f of on[k] || []) f({ isTrusted: true, target: form, composedPath: () => [e?.target || form], ...e }); };
  let n = 0;
  return {
    t, navigator, sent, fire,
    press: (more) => fire('pointerdown', more),
    submit: () => { const was = sent.length; password.value = `pw-${++n}`; fire('submit'); return sent.length - was; },
  };
}

let f = frame();
eq('sent by the page, many times: nothing is asked', Array.from({ length: 50 }, () => { f.t.now += 1000; return f.submit(); }).reduce((a, x) => a + x, 0), 0);
f.press({ isTrusted: false });
eq('a press made up by the page isn\'t one', f.submit(), 0);
f.press(); const at = 1_000_000 + f.t.now; f.t.now += 800;
eq('the person\'s: asked', [f.submit(), f.sent.at(-1).t, f.sent.at(-1).password.startsWith('pw-')], [1, 'captured', true]);
eq('and when it was goes with it', f.sent.at(-1).press, at);
eq('once', [f.submit(), f.submit()], [0, 0]);
f.press(); f.press();
eq('two before one form are one', [f.submit(), f.submit()], [1, 0]);
f.fire('keydown', { key: 'a' });
eq('a key is a press too', f.submit(), 1);
f.fire('keydown', { key: 'a', repeat: true });
eq('held down, it isn\'t another', f.submit(), 0);
f.press(); f.t.now += 61_000;
eq('a minute later it is worth nothing', f.submit(), 0);
f = frame();
f.navigator.userActivation.isActive = true;
eq('one in a frame inside, by the browser\'s word: asked, without a time', [f.submit(), f.sent.at(-1).press], [1, 0]);
eq('once while it lasts', f.submit(), 0);
end('pwext-press-test');
