// popup.js — the toolbar's popup, and the only place where a question is answered: which login of another host, saving,
// updating, a form inside another site's page and, in Firefox, every fill. A page can't draw over it or press in it, but it
// can have the person pressing keys or clicking when it opens. So nothing here has the focus to begin with, and every
// button waits half a second after each drawing, and after any key that arrives before that.
const api = globalThis.browser ?? globalThis.chrome;
const msg = (k, ...subs) => api.i18n.getMessage(k, subs.map(String)) || k;
const main = document.querySelector('main');
document.documentElement.lang = api.i18n.getUILanguage();
document.documentElement.dir = api.i18n.getMessage('@@bidi_dir') || 'ltr';
document.querySelector('h1').textContent = msg('name');
const open = document.getElementById('open');
open.textContent = msg('openPasswords');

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
const button = (label, run, primary) => { const b = h('button', primary ? 'act main' : 'act', label); b.addEventListener('click', run); return b; };
const send = async (t, more) => { try { return (await api.runtime.sendMessage({ t, tab, ...more })) || {}; } catch { return { error: 'unavailable' }; } };

const WHY = { unavailable: 'errUnavailable', none: 'errNone', off: 'errOff', denied: 'errDenied', mismatch: 'errDenied', busy: 'errBusy', moved: 'errMoved', cancelled: 'errCancelled', 'not-found': 'errNoForm' };
const oops = (e) => msg(WHY[e] || 'errUnavailable');
// every drawing takes the focus away from whatever had it and starts the wait again
const say = (...kids) => { main.replaceChildren(...kids.filter(Boolean)); document.activeElement?.blur?.(); settle(); };
const bye = () => window.close();
const failed = (e) => say(h('p', '', oops(e)), h('div', 'acts', button(msg('close'), bye)));

let tab = -1;

const face = (name) => h('span', 'avatar', (name || '?').slice(0, 1));
const lines = (a, b) => h('div', '', h('b', '', a), h('small', '', b));

// One question at a time: what, about whom, what to know before, and its buttons. After any of them the popup is gone.
function question(what, who, notes, buttons) {
  say(h('p', '', what), h('div', 'row', face(who[1] || who[0]), lines(...who)), ...notes.filter(Boolean).map((n) => h('div', 'note', n)), h('div', 'acts', ...buttons.filter(Boolean)));
}

const unfit = (v) => (v.why === 'away' ? msg('sendsTo', v.to.join(', ')) : msg('sendsUnknown'));

function pick(f, l, what, how) {
  return async () => {
    say(h('p', '', msg('filling')));
    const r = await send('pick', { frame: f.frame, origin: f.origin, id: l.id, what, how });
    if (r.error) failed(r.error); else bye();
  };
}

function askFill(f, l, what) {
  const other = l.kind === 'site';
  question(msg('confirmFill', f.host), [l.user || l.title, l.title], [
    f.verdict.place === 'foreign' && msg('insideOther', f.host),
    other && msg('otherHost', l.host, f.host),
  ], [
    button(msg('cancel'), async () => { await send('drop'); bye(); }),
    other && button(msg('alwaysHere'), pick(f, l, what, 'always')),
    button(msg(other ? 'useOnce' : 'fill'), pick(f, l, what, other ? 'once' : 'exact'), true),
  ]);
}

function askSave(o) {
  const act = (name) => async () => {
    say(h('p', '', msg(o.status === 'locked' && name === 'save' ? 'unlocking' : 'saving')));
    const r = await send('answer', { act: name });
    if (r.error) failed(r.error); else bye();
  };
  const changed = o.status === 'changed';
  question(msg(changed ? 'askUpdate' : 'askSave'), [o.user || msg('noUser'), o.host], [o.status === 'locked' && msg('lockedSave')], [
    !changed && button(msg('never'), act('never')),
    button(msg('notNow'), act('dismiss')),
    button(msg(changed ? 'update' : o.status === 'locked' ? 'unlockSave' : 'save'), act('save'), true),
  ]);
}

function row(f, l) {
  const what = f.form === 'code' ? 'code' : 'login';
  const kids = [face(l.title || l.user), lines(l.user || l.title, l.kind === 'site' ? msg('savedFor', l.host) : l.kind === 'insecure' ? msg('insecure') : l.title)];
  if (l.kind === 'insecure' || f.form === 'none' || !f.verdict.send) return h('div', 'row off', ...kids);
  const b = h('button', 'row', ...kids);
  b.addEventListener('click', l.kind === 'exact' && f.verdict.place !== 'foreign' ? pick(f, l, what, 'exact') : () => askFill(f, l, what));
  return b;
}

async function draw() {
  say(h('p', '', msg('loading')));
  const s = await send('state');
  // opened by a pick or a card in the page: only that question
  if (s.proposal?.ask === 'fill' && s.state === 'ready') {
    const f = s.frames.find((x) => x.frame === s.proposal.frame && x.origin === s.proposal.origin);
    const l = f?.logins.find((x) => x.id === s.proposal.id && x.kind !== 'insecure');
    if (l && f.verdict.send) askFill(f, l, s.proposal.what); else failed('moved');
    return;
  }
  if (s.offer) { askSave(s.offer); return; }
  const out = [];
  if (s.state === 'locked') {
    out.push(h('p', '', msg('locked')), h('div', 'acts', button(msg('unlock'), async () => { say(h('p', '', msg('unlocking'))); const r = await send('unlock'); if (r.error) failed(r.error); else draw(); }, true)));
  } else if (s.state !== 'ready') out.push(h('p', '', oops(s.state)));
  else if (!s.frames.length) out.push(h('p', '', msg('noPage')));
  else {
    for (const f of s.frames) {
      out.push(h('h2', '', f.frame === 0 ? f.host : msg('insidePage', f.host)));
      if (f.form !== 'none' && !f.verdict.send) out.push(h('div', 'note', unfit(f.verdict)));
      const list = f.logins.filter((l) => f.form !== 'code' || l.code);
      for (const l of list) out.push(row(f, l));
      if (!list.length) out.push(h('p', '', msg(f.form === 'code' ? 'noCodes' : 'noLogins')));
      else if (f.form === 'none') out.push(h('p', '', h('small', '', msg('noForm'))));
    }
  }
  say(...out);
}

open.addEventListener('click', async () => { await send('open'); bye(); });
const [t] = await api.tabs.query({ active: true, currentWindow: true });
tab = t ? t.id : -1;
draw();
