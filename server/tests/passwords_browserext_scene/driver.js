// driver.js — goes after the theme bundle in tests/app_scene_headless.sh passwords_browserext_scene: Passwords → Browsers and sites,
// LordOS's extension in each browser of the computer (apps/passwords/BrowserExt.jsx), over a made-up vault and made-up browsers:
//   1 none installed    2 one just installed    3 the question before removing    4 one linked, one just removed, one that isn't ours    5 narrow
// Each button asks for its own browser once; nothing is asked by opening the page; no browser, no section. Run it in ar too.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), rt = globalThis.__lordos.require('@lordos/runtime');
  const V = globalThis.__fakeVault, X = V.ext, P = (k, p) => sdk.t(`passwords.${k}`, p), E = (k, p) => P(`web.ext.${k}`, p);
  const log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${ok || !extra ? '' : ` (${extra})`}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ids = (s) => { const out = [], walk = (n, up) => { if (!n) return; if (n.text === s && up && box(up)) out.push(up); for (let c = n.first; c; c = c.next) walk(c, n.id || up); }; for (const r of rt.hostRoots()) walk(r.node, 0); return out.sort((a, b) => box(a)[1] - box(b)[1]); };
  const has = (s) => ids(s).length > 0;
  const wait = async (what, ok, extra) => { for (let i = 0; i < 40 && !ok(); i++) await sleep(200); step(what, ok(), extra?.()); };
  const press = async (s, k = 0, inside) => { for (let i = 0; i < 20 && !has(s); i++) await sleep(200); const l = ids(s).filter((x) => !inside || box(x)[0] < lord.screen.width * 0.75), id = k < 0 ? l[l.length + k] : l[k]; if (!id) { step(`something to press: ${s}`, false); return; } const b = box(id); for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, b[0] + b[2] / 2, b[1] + b[3] / 2, 0); await sleep(500); };
  const shot = async (n, name) => {
    await sleep(800);
    let ok = false;
    try { const id = await sdk.media.screenshot('screenshots'), r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null; ok = !!(r && r.ok !== false); } catch (e) { log(`shot ${n} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  let w = 0;
  const frame = async (width) => { sdk.wm.setFrame(w, { x: Math.round((lord.screen.width - width) / 2), y: 50, w: width, h: 660 }); await sleep(500); };
  const again = async () => { if (w) { sdk.wm.close(w); await sleep(600); } w = sdk.wm.open('passwords'); await sleep(1200); await frame(1080); await press(P('side.browsers')); await sleep(600); };
  const now = Math.floor(Date.now() / 1000), link = (n, name, program) => V.links.push({ id: String(n).repeat(16), name, program, vault: 0, created: now - 86400 });
  V.answers['web-list'] = () => ({ ok: true, suffixes: true, browsers: [], never: [], done: [] });
  const C = { id: 'chromium', name: 'Chromium', state: 'off', all: false, keeps: true }, G = { id: 'google-chrome', name: 'Google Chrome', state: 'off', all: true, keeps: true }, F = { id: 'firefox-esr', name: 'Firefox', state: 'off', all: true, keeps: false };
  (async () => {
    await sleep(2500);
    sdk.getApp('passwords').protected = false;
    sdk.wm.setProtected = () => {};
    V.main = { exists: true, unlocked: true, count: 4, autolock: 300, places: true, format: 'kdbx', mainKey: 'password', kdf: { alg: 'argon2', mib: 64, passes: 9 }, slots: [], place: { ok: true, state: 'ok', kind: 'kdbx', disk: '', removable: false, name: 'Passwords.kdbx', folder: '~/Passwords' } };
    await again();
    step('no browser here: no section', !has(E('title')) && has(P('web.none')));
    X.rows = [C, G, F].map((x) => ({ ...x }));
    await again();
    await wait('a row and a button for each browser, and nothing done yet', () => has('Chromium') && has('Google Chrome') && has('Firefox') && ids(E('install')).length === 3 && !X.asked.length, () => `${ids(E('install')).length} ${X.asked}`);
    step('which ones are for the whole computer', ids(E('all')).length === 2);
    await shot(1, 'none installed');
    await press(E('install'));
    await wait('Chromium, and only that one', () => X.asked.join() === 'chromium on' && has(E('on', { browser: 'Chromium' })) && ids(E('install')).length === 2, () => X.asked.join());
    await shot(2, 'one installed');
    // two of its profiles, one with a name the person gave it; and another browser that the person called "Chromium"
    link(1, 'Chromium', 'chromium'); link(2, 'La de casa', 'chromium');
    X.rows[2].state = 'on'; link(3, 'Chromium 9', 'firefox-esr');
    await again();
    await wait('linked ones say so', () => has(E('linked', { browser: 'Chromium' })) && has(E('linked', { browser: 'Firefox' })));
    await press(P('web.take'), 1);
    await wait('a question before taking it from everybody', () => has(E('removeAsk', { browser: 'Firefox' })) && X.asked.length === 1);
    await shot(3, 'the question');
    await press(P('cancel'));
    step('no: nothing', X.asked.length === 1);
    await press(P('web.take'), 0);
    step('and none about the others for Chromium\'s', !has([E('removeBody', { browser: 'Chromium' }), E('removeAll')].join(' ')));
    await press(P('web.take'), -1, true);
    await wait('taken away, and it can\'t ask any more', () => X.asked[1] === 'chromium off' && has(E('gone', { browser: 'Chromium' })), () => X.asked.join());
    step('all of its links go, whatever they are called, and only its own', V.links.map((l) => l.name).join() === 'Chromium 9', V.links.map((l) => l.name).join());
    step('and nothing is left to doubt', !has(E('unsure', { browser: 'Chromium' })));
    // one from before, whose program isn't known yet, and a list that can't be read: it is said
    for (const [what, set] of [['one from before', () => link(4, 'Chromium 3', '')], ['a list that can\'t be read', () => { V.badLinks = true; }]]) {
      X.rows[0].state = 'on'; await again(); set();
      const was = V.links.map((l) => l.name).join();
      await press(P('web.take'), 0);
      await wait(`${what}: a question first`, () => has(E('removeAsk', { browser: 'Chromium' })));
      await press(P('web.take'), -1, true);
      await wait(`${what}: it may be linked still, and it is said`, () => has(E('unsure', { browser: 'Chromium' })) && V.links.map((l) => l.name).join() === was, () => V.links.map((l) => l.name).join());
    }
    V.badLinks = false; V.links = V.links.filter((l) => l.program);
    await again();
    X.next = { error: 'denied' };
    await press(E('install'), 1);
    await sleep(700);
    step('not an administrator: said, and nothing changes', has(E('err.denied', { browser: 'Google Chrome' })) && X.rows[1].state === 'off');
    Object.assign(X.rows[1], { state: 'other', path: '/usr/share/google-chrome/extensions/jdkpbifmlakdgfakopchnlcdolcaldka.json' });
    await press(P('side.all')); await press(P('side.browsers'));
    await sleep(3500);
    step('something that isn\'t ours: said, and no button', has(E('other', { path: X.rows[1].path })) && ids(E('install')).length === 1);
    await shot(4, 'the rest');
    await frame(620);
    await shot(5, 'narrow');
    log('done');
  })().catch((e) => step(`the scene ended with ${e && e.message}\n${e && e.stack}`, false));
})();
