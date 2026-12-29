// driver.js — goes after the theme bundle in tests/app_scene_headless.sh openways_scene: "More Options" (sdk/openways.jsx, docs/UNLOCK-METHODS.md 4.4) by itself, in sheets
// like those of safes, Passwords and Backups, over made-up ways: the usual way first, the list, the keys, the reasons, a small window, one way only. The last picture is what the
// sign-in screen may look like with it, which isn't built (docs/LOGIN-KEY.md). SCENE_SIZE=1500x1000; es, de, fi and ar, dark and light. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), React = globalThis.__lordos.require('react'), P = globalThis.__appScene;
  const { View, Text, Button, PasswordField, usePassword, useTheme, useOpenWays, MoreOptions, WayList, backToFields, useSecurityKey, useKeyEntry, SecurityKey, ScrollView, FileBadge } = sdk;
  const h = React.createElement;
  const log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const T = (k, v) => sdk.t(k, v).replace(/\u200f/g, ''), HOW = (k) => T(`safes.how.${k}`), M = (k) => T(`passwords.method.${k}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ids = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  // (the busy computer: what has to be is asked for two seconds and a half)
  const step = async (what, ok) => { let v = ok(), n = 0; while (!v && n++ < 25) { await sleep(100); v = ok(); } log(`${what} ${v ? 'done' : 'missing'}`); };
  const press = async (id, wait = 400) => { if (!id) { log('nothing to press missing'); return; } const l = box(id), x = l[0] + l[2] / 2, y = l[1] + l[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, 0); await sleep(wait); };
  const key = async (code, name, ch = '') => { globalThis.__lordKey(code, 1, name, ch, name, 0); globalThis.__lordKey(code, 0, name, ch, name, 0); await sleep(300); };
  let n = 0;
  const shot = async (name) => {
    n++; await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };

  // ---- a sheet like the ones of the three apps, with its own fields ----
  const W = (...k) => k.map((kind) => ({ kind }));
  const D = 'YubiKey 5C NFC', seen = {};
  const KEYS = { none: { keys: 0 }, one: { keys: 1, name: D, pin: true, tries: 8 }, locked: { keys: 1, name: D, pin: true, tries: 0 } };
  const said = { insert: 'insert', insertWhy: 'insertWhy', here: 'here', other: 'other', otherWhy: 'otherWhy', touch: 'touch', bare: 'bare', bareWhy: 'bareWhy', looking: 'looking' };
  const keyTexts = () => ({ ...Object.fromEntries(Object.entries(said).map(([k, v]) => [k, T(`safes.sk.${v}`)])), pin: T('safes.cfg.pin.field'), pinWhy: T('safes.sk.pinWhy'), locked: T('settings.keys.locked'), lockedWhy: () => T('safes.sk.lockedTouch'), optional: T('passwords.fido.pinOptional'), error: (c) => c });
  function Card({ id, icon, title, sub, ways, last, made, plugged = 'none', many, confirm, open, action, names, width = 400, height, note }) {
    const t = useTheme(), pw = usePassword(), rec = usePassword();
    const live = useSecurityKey({ on: true, ask: () => Promise.resolve(KEYS[plugged]) });
    const w = useOpenWays({ ways, last, made, key: live, many, confirm, names, onPick: (k) => { seen[id].cleared++; seen[id].picked = k; pw.clear(); rec.clear(); } });
    const e = useKeyEntry({ key: live, use: 'open', wants: true });
    seen[id] = { cleared: 0, ...seen[id], w };
    React.useEffect(() => { if (open) w.show(); }, []);
    React.useEffect(() => sdk.addListener?.('keydown', (ev) => { if (ev.key === 'Escape' && !backToFields()) seen.closed = true; }), []);
    const body = w.open ? h(WayList, { w }) : h(React.Fragment, null,
      w.way === 'password' || w.way === 'both' || w.way === 'passkey' ? h(PasswordField, { field: pw, placeholder: M('password') }) : null,
      w.way === 'key' || w.way === 'both' ? h(SecurityKey, { e, texts: keyTexts(), Field: ({ field, ...p }) => h(PasswordField, { field, ...p }) }) : null,
      w.way === 'recovery' ? h(PasswordField, { field: rec, placeholder: M('recovery') }) : null,
      w.way === 'recovery' ? h(Text, { style: { fontSize: 12, color: t.textDim, textAlign: 'start' } }, HOW('recoveryHint')) : null,
      h(MoreOptions, { w }));
    const inner = h(View, { style: { gap: 12, padding: 20 } },
      h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 12 } }, icon,
        h(View, { style: { flex: 1, minWidth: 0, gap: 2 } }, h(Text, { style: { fontSize: 15, fontWeight: 600, color: t.text, textAlign: 'start' } }, title),
          h(Text, { style: { fontSize: 12, color: t.textDim, textAlign: 'start' } }, w.open ? w.ask : sub))),
      body, note ? h(Text, { style: { fontSize: 12, lineHeight: 1.4, color: t.textDim, textAlign: 'start' } }, note) : null);
    return h(View, { style: { width, ...(height ? { height } : null), borderRadius: 12, overflow: 'hidden', backgroundColor: t.windowBg, border: `1px solid ${t.separator}`, boxShadow: '0 14px 40px rgba(0,0,0,0.35)' } },
      height ? h(ScrollView, { style: { flex: 1 } }, inner) : inner,
      h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 8, padding: 14, paddingTop: 2 } }, h(Button, { label: T('files.cancel') }), w.open ? null : h(Button, { primary: true, label: action || T('files.menu.open') })));
  }
  const appIcon = (id) => { const A = sdk.getApp(id)?.Icon; return A ? h(A, { size: 40 }) : null; };
  const safe = () => h(sdk.SafeIcon, { size: 40 }), open = (name) => T('safes.open.title', { name });
  const three = W('password', 'key', 'recovery');
  const BOARDS = {
    six: () => [
      { id: 'a', icon: safe(), title: open('Fotos'), sub: '~/Documentos', ways: three, made: 'password' },
      { id: 'b', icon: safe(), title: open('Fotos'), sub: '~/Documentos', ways: three, last: 'password', open: true },
      { id: 'c', icon: safe(), title: open('Fotos'), sub: '~/Documentos', ways: W('recovery') },
      { id: 'd', icon: appIcon('passwords'), title: open('Personal'), sub: HOW('name.both'), ways: W('both', 'recovery'), plugged: 'one' },
      { id: 'e', icon: appIcon('passwords'), title: open('Personal'), sub: '', ways: W('both', 'recovery'), plugged: 'locked', open: true },
      { id: 'f', icon: appIcon('backup'), title: T('safes.cfg.password.title'), sub: '', ways: W('key', 'recovery'), made: 'key', confirm: true, action: T('safes.cfg.next') },
    ],
    all: () => [
      { id: 'g', icon: appIcon('passwords'), title: open('Trabajo'), sub: '', ways: W('password', 'passkey', 'keyfile', 'key', 'both', 'recovery'), last: 'keyfile', plugged: 'one', open: true },
      { id: 's', icon: safe(), title: open('Fotos'), sub: '~/Documentos', ways: W('both', 'password', 'key', 'recovery'), last: 'key', open: true, width: 320, height: 260 },
    ],
  };
  function Board() {
    const which = sdk.useStore(board);
    if (which === 'login') return h(Login);
    return h(View, { key: which, style: { flex: 1, flexDirection: 'row', flexWrap: 'wrap', gap: 26, padding: 30, alignContent: 'flex-start', alignItems: 'flex-start', backgroundColor: useTheme().mode === 'dark' ? '#121216' : '#e9e9ee' } }, BOARDS[which]().map((c) => h(Card, { key: c.id, ...c })));
  }
  // only a drawing: the sign-in screen with the same component
  function Login() {
    const pw = usePassword(), live = useSecurityKey({ on: true, ask: () => Promise.resolve(KEYS.none) }), w = useOpenWays({ ways: three, last: 'key', key: live });
    seen.login = { w };
    React.useEffect(() => { w.show(); }, []);
    return h(View, { style: { flex: 1, alignItems: 'center', justifyContent: 'center', gap: 16, background: 'linear-gradient(160deg, #1b2a4a, #3a2458)' } },
      h(View, { style: { width: 96, height: 96, borderRadius: 48, backgroundColor: 'rgba(255,255,255,0.18)', alignItems: 'center', justifyContent: 'center' } }, h(Text, { style: { fontSize: 40, fontWeight: 600, color: '#fff' } }, 'A')),
      h(Text, { style: { fontSize: 22, fontWeight: 600, color: '#fff' } }, 'Alex'),
      h(View, { style: { width: 360, gap: 12 } }, w.open ? h(WayList, { w }) : h(React.Fragment, null, h(PasswordField, { field: pw, placeholder: M('password') }), h(MoreOptions, { w }))));
  }
  const board = sdk.createStore('six');

  (async () => {
    await sleep(2500);
    sdk.registerBuiltinApp({ id: 'openways', name: 'Fotos', builtin: true, size: [1420, 860], minSize: [300, 200], Component: Board });
    const id = sdk.wm.open('openways');
    await sleep(900);
    const win = sdk.windows.get().find((w) => w.app === 'openways' || w.id === id || w.id === 'openways');
    if (win) sdk.wm.setFrame(win.id, { x: 40, y: 40, w: 1420, h: 860 });
    await sleep(900);
    const w = (c) => seen[c].w;
    await step('the way it was made with is first', () => w('a').way === 'password' && !w('a').open);
    await step('one way only: no link', () => w('c').rows.length === 1 && ids(HOW('more')).length === 3);
    await step('the list, with the one used last time', () => ids(HOW('last')).length === 1 && w('b').rows.map((r) => r.kind).join() === 'password,key,recovery');
    await step('a PIN that is locked: why', () => ids(HOW('locked')).length === 1);
    await shot('six');
    // the newest list has the keys: the one of the locked PIN
    await key(1, 'Escape');
    await step('Escape goes back to the fields, and the sheet stays', () => !w('e').open && w('e').way === 'both' && !seen.closed && seen.e.cleared === 0);
    await key(108, 'ArrowDown'); await key(108, 'ArrowDown'); await key(103, 'ArrowUp');
    await shot('arrows');
    await key(28, 'Enter');
    await step('the arrows and Enter pick one, and what was typed is cleared once', () => !w('b').open && w('b').way === 'key' && seen.b.cleared === 1 && seen.b.picked === 'key');
    w('b').show(); await sleep(300);
    await step('after another was picked, the order is the same', () => w('b').rows.map((r) => r.kind).join() === 'password,key,recovery');
    await key(28, 'Enter');
    await step('Enter at once is the way it was already: nothing is cleared', () => !w('b').open && w('b').way === 'key' && seen.b.cleared === 1);
    await key(1, 'Escape');
    await step('with no list open, Escape is the sheet\'s', () => seen.closed === true);
    // pressed with the pointer
    await press(ids(HOW('more'))[0], 500);
    await step('the link opens the list', () => w('a').open);
    await press(ids(M('recovery')).find((i) => (sdk.direction() === 'rtl' ? 1500 - box(i)[0] - box(i)[2] : box(i)[0]) < 480 && box(i)[1] < 420), 500);
    await step('and a press picks', () => w('a').way === 'recovery' && !w('a').open && seen.a.cleared === 1);
    await shot('picked');
    board.set('all'); await sleep(900);
    await step('every way there is, the recovery key at the end', () => w('g').rows.map((r) => r.kind).join() === 'keyfile,both,password,passkey,key,recovery');
    await key(107, 'End');
    await step('the last one comes into sight in a small sheet', () => { const l = ids(M('recovery')).map(box); return l.length === 2 && l.every((b) => b[1] > 0) && l.some((b) => b[0] > 500 && b[1] + b[3] < 40 + 42 + 30 + 260); });
    await shot('all');
    board.set('login'); await sleep(900);
    await shot('login-later');
    log('done');
  })();
})();
