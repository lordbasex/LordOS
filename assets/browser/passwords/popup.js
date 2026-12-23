// popup.js — the toolbar's popup: the logins for the page in front, and what is waiting to be saved. A page can't draw
// over it, so it is also the only place that fills a form inside another site's page.
const api = globalThis.browser ?? globalThis.chrome;
const msg = (k, ...subs) => api.i18n.getMessage(k, subs.map(String)) || k;
const main = document.querySelector('main');
document.documentElement.lang = api.i18n.getUILanguage();
document.documentElement.dir = api.i18n.getMessage('@@bidi_dir') || 'ltr';
document.querySelector('h1').textContent = msg('name');
const open = document.getElementById('open');
open.textContent = msg('openPasswords');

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
const say = (...kids) => main.replaceChildren(...kids.filter(Boolean));

let tab = -1;

function row(f, l) {
  const what = f.form === 'code' ? 'code' : 'login';
  const face = h('span', 'avatar', (l.title || l.user || '?').slice(0, 1));
  const name = h('div', '', h('b', '', l.user || l.title), h('small', '', l.kind === 'site' ? msg('savedFor', l.host) : l.kind === 'insecure' ? msg('insecure') : l.title));
  if (l.kind === 'insecure' || f.form === 'none' || f.risk === 'plain') return h('div', 'row off', face, name);
  const b = h('button', 'row', face, name);
  const go = (also) => async () => {
    const r = await send('pick', { frame: f.frame, origin: f.origin, id: l.id, what, also, to: f.to });
    if (r.error) say(h('p', '', oops(r.error)), h('div', 'acts', button(msg('back'), draw))); else window.close();
  };
  b.addEventListener('click', l.kind === 'exact' && f.risk === 'ok' && f.place !== 'foreign' ? go(false) : () => say(
    f.place === 'foreign' && h('div', 'note', msg('insideOther', f.host)),
    l.kind === 'site' && h('div', 'note', msg('otherHost', l.host, f.host)),
    f.risk === 'elsewhere' && h('div', 'note', msg('sendsElsewhere', f.to)),
    h('div', 'acts', button(msg('cancel'), draw), l.kind === 'site' && button(msg('alwaysHere'), go(true)), button(msg('useOnce'), go(false), true)),
  ));
  return b;
}

async function draw() {
  say(h('p', '', msg('loading')));
  const s = await send('state');
  const out = [];
  // picked in the page, confirmed here: this window is the browser's, no page can cover it or press in it
  const pr = s.state === 'ready' && s.proposal;
  const f = pr && s.frames.find((x) => x.frame === pr.frame && x.origin === pr.origin);
  const l = f && f.logins.find((x) => x.id === pr.id);
  if (l && f.risk !== 'plain') {
    const since = Date.now();
    const cancel = button(msg('cancel'), async () => { await send('drop'); draw(); });
    say(h('p', '', msg('confirmFill', f.host)),
      f.risk === 'elsewhere' && h('div', 'note', msg('sendsElsewhere', f.to)),
      l.kind === 'site' && h('div', 'note', msg('otherHost', l.host, f.host)),
      h('div', 'row', h('span', 'avatar', (l.title || l.user || '?').slice(0, 1)), h('div', '', h('b', '', l.user || l.title), h('small', '', l.title))),
      h('div', 'acts', cancel, button(msg('fill'), async () => {
        if (Date.now() - since < 500) return;                         // a key or click meant for the page
        const r = await send('pick', { frame: f.frame, origin: f.origin, id: l.id, what: pr.what, also: pr.also, to: f.to });
        if (r.error) say(h('p', '', oops(r.error)), h('div', 'acts', button(msg('back'), draw))); else window.close();
      }, true)));
    cancel.focus();
    return;
  }
  if (s.offer) {
    const act = (name) => async () => { const r = await send('answer', { act: name }); if (r.error) say(h('p', '', oops(r.error))); else draw(); };
    out.push(h('div', 'card', h('p', '', msg(s.offer.status === 'changed' ? 'askUpdate' : 'askSave')),
      h('div', 'row', h('span', 'avatar', (s.offer.user || s.offer.host).slice(0, 1)), h('div', '', h('b', '', s.offer.user || msg('noUser')), h('small', '', s.offer.host))),
      h('div', 'acts', button(msg('notNow'), act('dismiss')), button(msg(s.offer.status === 'changed' ? 'update' : 'save'), act('save'), true))));
  }
  if (s.state === 'locked') {
    out.push(h('p', '', msg('locked')), h('div', 'acts', button(msg('unlock'), async () => { say(h('p', '', msg('unlocking'))); const r = await send('unlock'); if (r.error) say(h('p', '', oops(r.error))); else draw(); }, true)));
  } else if (s.state !== 'ready') out.push(h('p', '', oops(s.state)));
  else if (!s.frames.length) out.push(h('p', '', msg('noPage')));
  else {
    for (const f of s.frames) {
      out.push(h('h2', '', f.frame === 0 ? f.host : msg('insidePage', f.host)));
      if (f.risk === 'plain') out.push(h('div', 'note', msg('sendsPlain')));
      const list = f.logins.filter((l) => f.form !== 'code' || l.code);
      for (const l of list) out.push(row(f, l));
      if (!list.length) out.push(h('p', '', msg(f.form === 'code' ? 'noCodes' : 'noLogins')));
      else if (f.form === 'none') out.push(h('p', '', h('small', '', msg('noForm'))));
    }
  }
  say(...out);
  main.querySelector('button')?.focus();                 // the keyboard's way in: Enter fills the first
}

addEventListener('keydown', (e) => {
  const step = { ArrowDown: 1, ArrowRight: 1, ArrowUp: -1, ArrowLeft: -1 }[e.key];
  if (!step) return;
  const all = [...document.querySelectorAll('button')];
  const turn = document.documentElement.dir === 'rtl' && /Left|Right/.test(e.key) ? -step : step;
  all[(all.indexOf(document.activeElement) + turn + all.length) % all.length]?.focus();
  e.preventDefault();
});
open.addEventListener('click', async () => { await send('open'); window.close(); });
const [t] = await api.tabs.query({ active: true, currentWindow: true });
tab = t ? t.id : -1;
draw();
