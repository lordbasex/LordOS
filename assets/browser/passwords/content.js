// content.js — in every https document: watches for sign-in fields, opens the menu when the person asks and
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
  let chosen = null;                // the form a login was picked in, while the popup asks about it

  const fieldsOf = (g) => [g.user, g.password, g.code, ...g.fresh].filter(Boolean);
  const groupOf = (el) => found.find((g) => fieldsOf(g).includes(el)) || null;
  // Every address the form can send to, read again each time it matters. One that can't be read is '', which
  // makes the whole form unfit (match.js, verdict).
  const actionsOf = (g) => (g.form ? [...new Set(pw.raw.actions(g.form).map((a) => { try { return new URL(a, pw.raw.base()).href; } catch { return ''; } }))] : []);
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

  // actions: the addresses the form had when this was judged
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
    unavailable: 'errUnavailable', none: 'errNone', off: 'errOff', denied: 'errDenied', refused: 'errDenied', mismatch: 'errDenied', busy: 'errBusy', 'too-many': 'errMany', moved: 'errMoved', cancelled: 'errCancelled',
  };
  const oops = (e) => msg(why[e] || 'errUnavailable');
  // it changed in LordOS while the menu was open (the vault locks by itself), or nobody remembers this one any more: the menu is read again, and it says so with what can be done
  const SINCE = ['locked', 'pair', 'off', 'gone'];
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
      const r = await send('menu', { actions, what: g.kind === 'code' ? 'code' : 'login' });
      const head = { head: r.host || location.host };
      const v = r.verdict;
      if (v && v.place === 'foreign') { show([head, { note: msg('foreign', r.host) }]); return; }
      if (v && !v.send) { show([head, { note: v.why === 'away' ? msg('sendsTo', v.to.join(', ')) : msg('sendsUnknown') }]); return; }
      if (r.error === 'pair') { show([head, { text: msg('pairFirst') }, { acts: [{ label: msg('pairButton'), main: true, run: () => { send('pair'); closeMenu(); } }] }]); return; }
      if (r.error === 'off') { show([head, { text: msg('errOff') }, { acts: [{ label: msg('openPasswords'), main: true, run: () => { send('open'); closeMenu(); } }] }]); return; }
      if (r.error === 'locked') {
        show([head, { text: msg('locked') }, { acts: [{ label: msg('unlock'), main: true, run: async () => {
          show([head, { text: msg('unlocking') }]);
          const u = await send('unlock');
          if (u.error) show([head, { text: oops(u.error) }]); else load();
        } }] }]);
        return;
      }
      if (r.error || !v) { show([head, { text: oops(r.error) }]); return; }
      show(rows(r, head));
    };

    // One already allowed here comes back at once; any other is LordOS's question, in its own window (background.js).
    const pick = (r0, button) => async () => {
      if (!same(actionsOf(g), actions)) { actions = actionsOf(g); load(); return; }           // changed since it was read: judged again
      if (button === 'pick') show([{ head: location.host }, { text: msg('answerThere') }]);
      const r = await send('fill', { sheet: r0.sheet, button, actions });
      if (r.outside) { chosen = g; if (r.opened) closeMenu(); else show([{ head: location.host }, { text: msg('confirmOutside') }]); return; }
      const bad = r.error || put(g, r, actions);
      if (SINCE.includes(bad)) load(); else if (bad) show([{ head: location.host }, { text: oops(bad) }]); else closeMenu();
    };

    const rows = (r, head) => {
      const out = [head];
      const what = g.kind === 'code' ? 'code' : 'login';
      if (g.fresh.length) {
        out.push({ row: { icon: 'dice', title: msg('suggest'), sub: msg('suggestSub'), run: async () => {
          const s = await send('generate');
          if (SINCE.includes(s.error)) { load(); return; }
          if (s.error) { show([head, { text: oops(s.error) }]); return; }
          show([head, { text: msg('suggested') }, { text: s.password, mono: true }, { acts: [
            { label: msg('back'), run: () => show(rows(r, head)) },
            { label: msg('usePassword'), main: true, run: () => {
              const now = still(g);
              if (!now || !same(actionsOf(now), actions)) { show([head, { text: oops('moved') }]); return; }
              for (const f of now.fresh) if (f.type === 'password') type(f, s.password);
              closeMenu();
            } }] }]);
        } } });
        if (g.kind === 'signup') { out.push({ line: true }, openRow); return out; }
      }
      r.logins.forEach((l, i) => out.push({ row: { icon: what === 'code' ? 'clock' : 'user', title: what === 'code' ? msg('fillCode') : l.user || l.title, sub: what === 'code' ? l.user || l.title : l.user ? l.title : l.host, run: pick(r, `l${i}`) } }));
      out.push({ row: { icon: 'find', title: msg(r.logins.length ? 'otherAccount' : 'lookIn'), sub: msg('lordosAsks'), run: pick(r, 'pick') } });
      if (!r.logins.length) out.push({ small: msg('notTold') });
      out.push({ line: true }, openRow, { row: { icon: 'lock', title: msg('lock'), run: () => { send('lock'); closeMenu(); } } });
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
    if (!e.repeat) press();
    // Alt+Down, as in a combo box: the menu from the keyboard
    if (e.key === 'ArrowDown' && e.altKey && key && inner(e) === key.field) { e.preventDefault(); e.stopImmediatePropagation(); openMenu(key.field, true); }
    if (e.key === 'Escape' && menu) { e.stopImmediatePropagation(); closeMenu(); }
    if (e.key === 'Enter' && inner(e) instanceof HTMLInputElement) capture(inner(e));
  }, true);
  addEventListener('pointerdown', (e) => { if (e.isTrusted) press(); }, true);
  addEventListener('mousedown', (e) => {
    if (menu && e.isTrusted && !menu.layer.has(e.target) && !key?.layer.has(e.target)) closeMenu();
  }, true);
  const moved = () => { key?.place(); menu?.place(); card?.place(); };
  addEventListener('scroll', moved, { capture: true, passive: true });
  addEventListener('resize', moved, { passive: true });

  // ---- a password was sent: worth keeping? ----

  // A page can send its form by itself as often as it likes, with another password each time, and the browser says of that event what
  // it says of a person's. So each press of theirs in this document is worth one question to LordOS, for a minute: a site may
  // check something first, or send the form from a script. A press in a frame inside (a captcha's) is only known by the browser's word.
  // Which press it was goes with it: for all the frames of a tab together it is worth one too (background.js).
  const PRESS_MS = 60_000, ACTIVE_MS = 5_000;
  let pressed = -Infinity, spent = -Infinity;
  function press() { pressed = performance.now(); }
  function theirs() {
    const now = performance.now();
    const own = now - pressed <= PRESS_MS;
    if (!own && !(navigator.userActivation?.isActive && now - spent > ACTIVE_MS)) return null;
    const at = own ? Date.now() - (now - pressed) : 0;             // 0: seen in another frame, and when isn't known
    pressed = -Infinity;
    spent = now;
    return { at };
  }

  let last = '', forget = 0;
  function capture(el) {
    const g = groupOf(el) || (found = pw.find(), groupOf(el)) || (el.form ? found.find((x) => x.form === el.form) : found.find((x) => x.form === null));
    if (!g || g.kind === 'code' || g.kind === 'user') return;
    const from = g.fresh[0] || g.password;
    if (!from || !from.value || (g.fresh[1] && g.fresh[1].value !== from.value)) return;
    const user = g.user ? g.user.value.trim() : '';
    const sig = `${user}\n${from.value}`;
    const theirPress = sig !== last && theirs();
    if (!theirPress) return;
    last = sig;
    clearTimeout(forget);
    forget = setTimeout(() => { last = ''; }, 3000);
    send('captured', { user, password: from.value, press: theirPress.at }).then(() => waitGone(g));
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
    if (performance.now() - spent > 500) press();               // (one made with an aid, with no pointer or key before it; not the one that Enter makes)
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
    const done = () => { const c = card; card = null; c?.layer.close(); };
    // nothing is kept from here: the button takes it to LordOS, which asks what to do
    card = pw.card([
      { head: msg('name') },
      { text: msg('askSave') },
      { row: { icon: 'user', title: o.user || msg('noUser'), sub: o.host, off: true } },
      { acts: [
        { label: msg('notNow'), run: () => { send('dismiss', { id: o.id }); done(); } },
        { label: msg('saveMore'), main: true, run: async () => {
          card?.set([{ head: msg('name') }, { text: msg('answerThere') }]);
          const r = await send('keep', { id: o.id });
          if (!r.error || r.error === 'cancelled') done(); else card?.set([{ head: msg('name') }, { text: oops(r.error) }, { acts: [{ label: msg('close'), run: done }] }]);
        } },
      ] },
      { small: msg('chooseThere') },
    ], () => { card = null; });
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
      const g = m.chosen ? chosen && still(chosen) : target();
      chosen = null;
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
