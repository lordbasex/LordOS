// content.js — in every http and https document: watches for sign-in fields, opens the menu when the person asks and
// types what LordOS answered. The page is hostile until proven otherwise and never proven: nothing it says is believed,
// nothing is filled without a click or key of the person's in our own layer, and nothing it can't already see is put in it.
(() => {
  const pw = globalThis.lordosPw;
  const api = globalThis.browser ?? globalThis.chrome;
  if (!pw || pw.started || !(document instanceof HTMLDocument)) return;
  pw.started = true;
  const { msg } = pw;

  const framed = window.top !== window;
  // From the browser, not from the page. Where the browser doesn't have it, a frame counts as inside another site.
  const ancestors = () => { try { return location.ancestorOrigins ? [...location.ancestorOrigins] : null; } catch { return null; } };
  const send = async (t, more = {}) => {
    try { return (await api.runtime.sendMessage({ t, ...(framed ? { ancestors: ancestors() } : {}), ...more })) || {}; } catch { return { error: 'unavailable' }; }
  };

  let found = [];                   // this page's forms (detect.js)
  let key = null;                   // { field, group, layer, place }
  let menu = null;
  let card = null;

  const fieldsOf = (g) => [g.user, g.password, g.code, ...g.fresh].filter(Boolean);
  const groupOf = (el) => found.find((g) => fieldsOf(g).includes(el)) || null;
  // Every address the form can send to, read again each time it matters. LordOS's rules judge them all (background.js).
  const actionsOf = (g) => (g.form ? [...new Set(pw.raw.actions(g.form).map((a) => { try { return new URL(a, pw.raw.base()).href; } catch { return 'invalid:'; } }))] : []);
  const same = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);

  // ---- filling ----

  const setValue = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set;
  function type(el, text) {
    el.focus({ preventScroll: true });
    setValue.call(el, text);
    el.dispatchEvent(new Event('input', { bubbles: true, composed: true }));
    el.dispatchEvent(new Event('change', { bubbles: true, composed: true }));
  }

  // The same form, still there, still what it was, still in sight: a page can swap a field between the click and the answer.
  function still(g) {
    found = pw.find();
    const now = found.find((n) => n.kind === g.kind && n.form === g.form && n.user === g.user && n.password === g.password && n.code === g.code
      && n.fresh.length === g.fresh.length && n.fresh.every((f, i) => f === g.fresh[i]));
    return now && fieldsOf(now).every(pw.uncovered) ? now : null;
  }

  // actions: the addresses the form had when this was allowed
  function put(g, r, actions) {
    const now = still(g);
    if (!now || !same(actionsOf(now), actions)) return 'moved';
    if (r.code !== undefined) {
      if (!now.code) return 'moved';
      type(now.code, r.code);
      return null;
    }
    // the password first: what the page does when it sees the user name comes too late
    if (now.password && now.password.type === 'password') type(now.password, r.password);
    if (now.user && r.user) type(now.user, r.user);
    return null;
  }

  // ---- the menu ----

  const why = {
    unavailable: 'errUnavailable', none: 'errNone', off: 'errOff', denied: 'errDenied', mismatch: 'errDenied', busy: 'errBusy', moved: 'errMoved', cancelled: 'errCancelled',
  };
  const oops = (e) => msg(why[e] || 'errUnavailable');
  const openRow = { row: { icon: 'key', title: msg('openPasswords'), run: () => { send('open'); closeMenu(); } } };

  function closeMenu() { const m = menu; menu = null; m?.layer.close(); }

  async function openMenu(field, focus) {
    const g = groupOf(field) || (found = pw.find(), groupOf(field));
    if (!g || menu) { closeMenu(); return; }
    menu = pw.menu(field, [{ head: location.host }, { text: msg('loading') }], { focus, onclose: () => { menu = null; } });
    const here = menu;
    const show = (blocks) => { if (menu === here) here.set(blocks, focus); };
    let actions = actionsOf(g);

    const load = async () => {
      const r = await send('menu', { actions });
      if (r.foreign) { show([{ head: r.host }, { note: msg('foreign', r.host) }]); return; }
      const head = { head: r.host };
      if (r.error === 'locked') {
        show([head, { text: msg('locked') }, { acts: [{ label: msg('unlock'), main: true, run: async () => {
          show([head, { text: msg('unlocking') }]);
          const u = await send('unlock');
          if (u.error) show([head, { text: oops(u.error) }]); else load();
        } }] }]);
        return;
      }
      if (r.error) { show([head, { text: oops(r.error) }]); return; }
      if (r.risk === 'plain') { show([head, { note: msg('sendsPlain') }]); return; }
      show(rows(r, head));
    };

    const pick = (l, extra, what) => async () => {
      if (!same(actionsOf(g), actions)) { actions = actionsOf(g); load(); return; }           // changed since it was read: judged again
      const r = await send('fill', { id: l.id, what, actions, ...extra });
      if (r.outside) { if (r.opened) closeMenu(); else show([{ head: location.host }, { text: msg('confirmOutside') }]); return; }
      const bad = r.error || put(g, r, actions);
      if (bad) show([{ head: location.host }, { text: oops(bad) }]); else closeMenu();
    };

    const rows = (r, head) => {
      const out = [head];
      const what = g.kind === 'code' ? 'code' : 'login';
      if (!r.https && !/^(localhost|127\.|\[::1\])/.test(r.host)) out.push({ note: msg('plainPage') });
      if (g.fresh.length) {
        out.push({ row: { icon: 'dice', title: msg('suggest'), sub: msg('suggestSub'), run: async () => {
          const s = await send('generate');
          if (s.error) { show([head, { text: oops(s.error) }]); return; }
          show([head, { text: msg('suggested') }, { text: s.password, mono: true }, { acts: [
            { label: msg('back'), run: () => show(rows(r, head)) },
            { label: msg('usePassword'), main: true, run: () => {
              const now = still(g);
              if (!now) { show([head, { text: oops('moved') }]); return; }
              for (const f of now.fresh) if (f.type === 'password') type(f, s.password);
              closeMenu();
            } }] }]);
        } } });
        if (g.kind === 'signup') { out.push({ line: true }, openRow); return out; }
      }
      const usable = r.logins.filter((l) => what !== 'code' || l.code);
      for (const l of usable) {
        const title = l.user || l.title, sub = l.user ? l.title : l.host;
        if (l.kind === 'insecure') { out.push({ row: { icon: 'lock', title, sub: msg('insecure'), off: true, dim: true } }); continue; }
        const go = l.kind === 'exact' && r.risk === 'ok'
          ? pick(l, {}, what)
          // another address of the same site, or a form that sends elsewhere: said in full, and one more click
          : () => show([head,
            l.kind === 'site' && { note: msg('otherHost', l.host, r.host) },
            r.risk === 'elsewhere' && { note: msg('sendsElsewhere', r.to) },
            { acts: [
              { label: msg('cancel'), run: () => show(rows(r, head)) },
              l.kind === 'site' && r.risk === 'ok' && { label: msg('alwaysHere'), run: pick(l, { also: true, sure: true }, what) },
              { label: msg('useOnce'), main: true, run: pick(l, { sure: true }, what) },
            ].filter(Boolean) }].filter(Boolean));
        out.push({ row: { icon: what === 'code' ? 'clock' : 'user', title, sub: l.kind === 'site' ? msg('savedFor', l.host) : sub, run: go } });
      }
      if (!usable.length) out.push({ text: msg(what === 'code' ? 'noCodes' : 'noLogins') });
      out.push({ line: true }, openRow);
      return out;
    };
    load();
  }

  // ---- the key in the field that has the focus ----

  function dropKey() { const k = key; key = null; k?.layer.close(); }
  function onFocus(el) {
    if (!(el instanceof HTMLInputElement)) { return; }
    if (key?.field === el) return;
    dropKey();
    found = pw.find();
    const g = groupOf(el);
    if (!g || !pw.uncovered(el)) return;
    const k = pw.key(el, () => { if (menu) closeMenu(); else openMenu(el, false); });
    key = { field: el, ...k };
  }
  const inner = (e) => (e.composedPath && e.composedPath()[0]) || e.target;
  addEventListener('focusin', (e) => { if (!menu?.layer.has(e.target) && !key?.layer.has(e.target)) onFocus(inner(e)); }, true);
  addEventListener('focusout', () => setTimeout(() => {
    const a = pw.raw.active();
    if (key && !menu && !(a === key.field || (a && pw.raw.openRoot(a)) || key.layer.has(a))) dropKey();
  }, 0), true);
  addEventListener('keydown', (e) => {
    if (!e.isTrusted) return;
    // Alt+Down, as in a combo box: the menu from the keyboard
    if (e.key === 'ArrowDown' && e.altKey && key && inner(e) === key.field) { e.preventDefault(); e.stopImmediatePropagation(); openMenu(key.field, true); }
    if (e.key === 'Escape' && menu) { e.stopImmediatePropagation(); closeMenu(); }
    if (e.key === 'Enter' && inner(e) instanceof HTMLInputElement) capture(inner(e));
  }, true);
  addEventListener('mousedown', (e) => {
    if (menu && e.isTrusted && !menu.layer.has(e.target) && !key?.layer.has(e.target)) closeMenu();
  }, true);
  const moved = () => { key?.place(); menu?.place(); card?.place(); };
  addEventListener('scroll', moved, { capture: true, passive: true });
  addEventListener('resize', moved, { passive: true });

  // ---- a password was sent: worth keeping? ----

  let last = '';
  function capture(el) {
    const g = groupOf(el) || (found = pw.find(), groupOf(el)) || (el.form ? found.find((x) => x.form === el.form) : found.find((x) => x.form === null));
    if (!g || g.kind === 'code' || g.kind === 'user') return;
    const from = g.fresh[0] || g.password;
    if (!from || !from.value || (g.fresh[1] && g.fresh[1].value !== from.value)) return;
    const user = g.user ? g.user.value.trim() : '';
    const sig = `${user}\n${from.value}`;
    if (sig === last) return;
    last = sig;
    setTimeout(() => { last = ''; }, 3000);
    send('captured', { user, password: from.value }).then(() => waitGone(g));
  }
  addEventListener('submit', (e) => {
    const f = e.target;
    if (!e.isTrusted || !(f instanceof HTMLFormElement)) return;
    found = pw.find();
    const g = found.find((x) => x.form === f);
    if (g) capture(g.fresh[0] || g.password || g.user);
  }, true);
  addEventListener('click', (e) => {
    if (!e.isTrusted) return;
    const b = inner(e) instanceof Element && pw.raw.closest(inner(e), 'button, input[type=submit], input[type=button], [role=button]');
    if (!b || menu?.layer.has(e.target)) return;
    const g = found.find((x) => (x.fresh[0] || x.password)?.value && (x.form ? pw.raw.contains(x.form, b) : true));
    if (g) capture(g.fresh[0] || g.password);
  }, true);

  // A page that signs in without loading another one: the offer comes when the password field is gone, never while it
  // is still there (a wrong password leaves it on screen).
  function waitGone(g) {
    let n = 0;
    const timer = setInterval(() => {
      const f = g.fresh[0] || g.password;
      if (++n > 40) { clearInterval(timer); return; }
      if (!pw.visible(f)) { clearInterval(timer); offer(); }
    }, 250);
  }

  async function offer() {
    if (framed || card) return;
    if (pw.find().some((g) => g.kind === 'login')) return;               // still (or again) at the sign-in: it didn't work
    const { offer: o } = await send('offer');
    if (!o || card) return;
    const say = (blocks) => card?.set(blocks);
    const done = () => { const c = card; card = null; c?.layer.close(); };
    const answer = (act) => async () => {
      if (o.status === 'locked' && act === 'save') say([{ head: msg('name') }, { text: msg('unlocking') }]);
      const r = await send('answer', { act });
      if (r.outside) { if (r.opened) done(); else say([{ head: msg('name') }, { text: msg('confirmOutside') }, { acts: [{ label: msg('close'), run: done }] }]); return; }
      if (r.error) { say([{ head: msg('name') }, { text: oops(r.error) }, { acts: [{ label: msg('close'), run: done }] }]); return; }
      if (!r.done || act !== 'save') { done(); return; }
      say([{ head: msg('name') }, { text: msg(o.status === 'changed' ? 'updated' : 'saved') }]);
      setTimeout(done, 2500);
    };
    card = pw.card([
      { head: msg('name') },
      { text: o.status === 'changed' ? msg('askUpdate') : msg('askSave') },
      { row: { icon: 'user', title: o.user || msg('noUser'), sub: o.host, off: true } },
      o.status === 'locked' && { text: msg('lockedSave') },
      { acts: [
        o.status !== 'changed' && { label: msg('never'), run: answer('never') },
        { label: msg('notNow'), run: answer('dismiss') },
        { label: msg(o.status === 'changed' ? 'update' : o.status === 'locked' ? 'unlockSave' : 'save'), main: true, run: answer('save') },
      ].filter(Boolean) },
    ].filter(Boolean), () => { card = null; });
  }

  // ---- the toolbar's popup asks ----

  const BEST = { login: 3, change: 3, code: 2, user: 1 };
  const target = () => (found = pw.find()).filter((g) => BEST[g.kind]).sort((a, b) => BEST[b.kind] - BEST[a.kind])[0] || null;
  api.runtime.onMessage.addListener((m, sender, reply) => {
    if (sender.id !== api.runtime.id || sender.tab || !m) return false;
    if (m.t === 'report') {
      const g = target();
      send('here', { form: g ? (g.kind === 'change' ? 'login' : g.kind) : 'none', actions: g ? actionsOf(g) : [] });
      return false;
    }
    if (m.t === 'pick') {
      const g = target();
      if (!g || (m.what === 'code') !== (g.kind === 'code')) { reply({ error: 'not-found' }); return false; }
      const actions = actionsOf(g);
      send('picked', { nonce: m.nonce, actions }).then((r) => {
        const bad = r.error || put(g, r, actions);
        reply(bad ? { error: bad } : { done: true });
      });
      return true;
    }
    return false;
  });

  const ready = () => { offer(); if (pw.raw.active() && pw.raw.shown()) onFocus(pw.raw.active()); };
  if (document.readyState === 'complete') ready(); else addEventListener('load', ready, { once: true });
})();
