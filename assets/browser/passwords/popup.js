// popup.js — the toolbar's popup: the logins allowed on this page, the way to LordOS's question for any other, and the questions
// of the browser's own side: a form inside another site's page and, in Firefox, every fill. A page can't draw over it or press in it, but it
// can have the person pressing keys or clicking when it opens. So nothing here has the focus to begin with, and every
// button waits half a second after each drawing, and after any key that arrives before that.
const api = globalThis.browser ?? globalThis.chrome;
const msg = (k, ...subs) => api.i18n.getMessage(k, subs.map(String)) || k;
const main = document.querySelector('main');
document.documentElement.lang = api.i18n.getUILanguage();
document.documentElement.dir = api.i18n.getMessage('@@bidi_dir') || 'ltr';
document.querySelector('h1').textContent = msg('name');
const foot = document.querySelector('footer');

// ---- when a press counts ----
const SETTLE_MS = 500;
let ready = 0;
const settle = () => { ready = performance.now() + SETTLE_MS; };
const early = () => performance.now() < ready;
addEventListener('keydown', (e) => {
  if (e.key === 'Escape') return;
  if (early() || e.repeat) { settle(); e.preventDefault(); e.stopImmediatePropagation(); return; }
  const step = { ArrowDown: 1, ArrowRight: 1, ArrowUp: -1, ArrowLeft: -1 }[e.key];
  if (!step) return;
  const all = [...document.querySelectorAll('button')];
  const turn = document.documentElement.dir === 'rtl' && /Left|Right/.test(e.key) ? -step : step;
  const at = all.indexOf(document.activeElement);
  all[at < 0 ? (turn > 0 ? 0 : all.length - 1) : (at + turn + all.length) % all.length]?.focus();
  e.preventDefault();
}, true);
// a button's own click on keyup or on a held key is stopped here too
for (const t of ['keyup', 'mousedown', 'click']) {
  addEventListener(t, (e) => {
    if (e.key === 'Escape' || (!early() && e.isTrusted)) return;
    if (t === 'mousedown') settle();                       // somebody clicking fast in the page keeps clicking here
    e.preventDefault(); e.stopImmediatePropagation();
  }, true);
}

const h = (tag, cls, ...kids) => {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  for (const k of kids) if (k) e.append(k);
  return e;
};
const send = async (t, more) => { try { return (await api.runtime.sendMessage({ t, tab, ...more })) || {}; } catch { return { error: 'unavailable' }; } };
const words = (w) => (typeof w === 'string' ? w : w[0] === 'plain' ? w[1] : msg(...w));
const bye = () => window.close();

let tab = -1;

// every drawing takes the focus away from whatever had it and starts the wait again
const draw = (...kids) => { foot.replaceChildren(); main.replaceChildren(...kids.filter(Boolean)); document.activeElement?.blur?.(); settle(); };

// A screen comes whole from background.js with its sheet's number. A press sends back that number and the button's name,
// never what was on it, and is followed by the end or by another screen.
function show(s) {
  if (s.done) { bye(); return; }
  if (s.error || !s.sheet) { draw(h('p', '', msg('errUnavailable'))); return; }
  const press = (button) => async () => {
    if (button === 'close') { bye(); return; }
    draw(h('p', '', msg('loading')));
    show(await send('press', { sheet: s.sheet, button }));
  };
  const face = (name) => h('span', 'avatar', (name || '?').slice(0, 1));
  const lines = (a, b) => h('div', '', h('b', '', a), h('small', '', b));
  const acts = s.buttons && h('div', 'acts', ...s.buttons.map((b) => { const e = h('button', b.main ? 'act main' : 'act', msg(b.text)); e.addEventListener('click', press(b.button)); return e; }));
  const button = (cls, text, run) => { const e = h('button', cls, text); e.addEventListener('click', run); return e; };
  const copy = (e, text) => async () => { try { await navigator.clipboard.writeText(text); e().textContent = msg('copied'); } catch { /* not in front any more */ } };
  if (s.code) {
    // shown because it was asked for, while it is good
    const time = h('small', '', '');
    let b = null;
    b = button('act main', msg('copy'), copy(() => b, s.code));
    draw(h('div', 'row', face(s.who[1] || s.who[0]), lines(s.who[0], s.who[1])), h('div', 'code', h('b', '', s.code.replace(/^(\d{3})(\d{3})$/, '$1 $2')), time, b));
    let left = s.left;
    const tick = () => { if (left < 1) { bye(); return; } time.textContent = msg('seconds', left--); setTimeout(tick, 1000); };
    tick();
  } else if (s.say) draw(h('p', '', words(s.say)), acts);
  else if (s.ask) draw(h('p', '', words(s.ask)), s.who && h('div', 'row', face(s.who[0] || s.who[1]), lines(s.who[0] || msg('noUser'), s.who[1])), ...s.notes.map((n) => h('div', 'note', words(n))), acts);
  else {
    draw(...s.list.flatMap((g) => [
      g.head && h('h2', '', words(g.head)),
      g.note && h('div', 'note', words(g.note)),
      ...g.rows.map((r) => {
        const e = h(r.button ? 'button' : 'div', r.button ? 'row' : 'row off', face(r.pick ? '…' : r.face), lines(words(r.name), words(r.detail)));
        if (r.button) e.addEventListener('click', press(r.button));
        if (!r.tools.length) return e;
        return h('div', 'card', e, h('div', 'tools', ...r.tools.map((t) => { let b = null; b = button('act', msg(t.text), t.button ? press(t.button) : copy(() => b, r.name)); return b; })));
      }),
      g.empty && h('p', '', h('small', '', words(g.empty))),
    ]));
    foot.replaceChildren(...s.foot.map((b) => button('', msg(b.text), press(b.button))));
  }
}

draw(h('p', '', msg('loading')));
const [t] = await api.tabs.query({ active: true, currentWindow: true });
tab = t ? t.id : -1;
api.runtime.connect({ name: `popup:${tab}` });
show(await send('sheet'));
