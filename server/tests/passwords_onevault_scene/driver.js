// driver.js — goes after the theme bundle in tests/app_scene_headless.sh passwords_onevault_scene: one browser uses one vault, chosen while
// linking it (sdk/webpwprompt.jsx, apps/passwords/Browsers.jsx, docs/PASSWORDS-BROWSER.md), over made-up ones:
//   1 which vault    2 the same, a locked one chosen    3 the six digits    4 the browsers and their vaults    5 unlinking one whose vault is locked
//   6 a browser asks and its vault is locked    7 a new password for a vault with a browser linked
//   10 that vault isn't in the list any more    11 asked while the person is in Passwords    12 …and while they type
//   8 what lord-server says of the browsers can't be read    9 one stopped being linked by itself
// And without a picture: an unlinking that fails leaves the row and says so; one that is done takes it; a new name
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), rt = globalThis.__lordos.require('@lordos/runtime');
  const V = globalThis.__fakeVault, t = sdk.t, E = V.items;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const nodes = (ok, parent) => { const out = [], walk = (n, up) => { if (!n) return; if (ok(n, up)) out.push(parent ? up : n.id); for (let c = n.first; c; c = c.next) walk(c, n.id || up); }; for (const r of rt.hostRoots()) walk(r.node, 0); return out; };
  const ids = (s) => nodes((n, up) => n.text === s && up && box(up), true);
  const has = (s) => ids(s).length > 0;
  const P = (k, p) => t(`passwords.${k}`, p);
  const wait = async (what, ok) => { for (let i = 0; i < 40 && !ok(); i++) await sleep(200); step(what, ok()); };
  const at = (id, dx) => { const b = box(id), x = b[0] + (dx ?? b[2] / 2), y = b[1] + b[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, 0); };
  const press = async (s, first) => { for (let i = 0; i < 20 && !has(s); i++) await sleep(200); const id = first ? ids(s)[0] : ids(s).pop(); if (!id) { step(`something to press: ${s}`, false); return; } at(id); await sleep(500); };
  // the switch at the end of the row that says so: the first switch whose middle is at that row's height
  const flip = async (s) => {
    const row = box(ids(s)[0]), y = row[1] + row[3] / 2;
    const sw = nodes((n) => n.id && box(n.id) && Math.abs(box(n.id)[1] + box(n.id)[3] / 2 - y) < 14 && box(n.id)[2] < 60 && box(n.id)[2] > 24 && box(n.id)[3] > 12 && Math.abs(box(n.id)[0] + box(n.id)[2] / 2 - row[0] - row[2] / 2) > 100).pop();
    if (sw) { at(sw); await sleep(700); }
    return !!sw;
  };
  const shot = async (n, name) => {
    await sleep(800);
    let ok = false;
    try { const id = await sdk.media.screenshot('screenshots'), r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null; ok = !!(r && r.ok !== false); } catch (e) { log(`shot ${n} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  let w = 0;
  const frame = async (width) => { sdk.wm.setFrame(w, { x: Math.round((lord.screen.width - width) / 2), y: 50, w: width, h: 610 }); await sleep(500); };
  const again = async () => { if (w) { sdk.wm.close(w); await sleep(600); } w = sdk.wm.open('passwords'); await sleep(1200); await frame(1080); };
  const now = Math.floor(Date.now() / 1000), DAY = 86400, L = (n, name, vault, days) => ({ id: String(n).repeat(16), name, vault, created: now - DAY * days });
  const own = (n, more) => ({ id: String(n).repeat(16), name: '', created: now, used: now, off: false, each: false, sites: [], ...more });
  const links = [L(1, 'Chrome', 1, 40), L(2, 'Chrome 2', 2, 3), L(3, 'Firefox', 0, 12)];
  V.links = links; V.errors = {};
  V.answers['web-list'] = (q, no) => ({ ok: true, suffixes: true, never: [], done: [], browsers: no === 1 ? [own(1, { sites: [{ origin: 'https://www.example.com', title: 'Demo Shop', user: 'ana@example.test', at: now - 600 }] })] : no ? [] : [own(3)] });
  const W = globalThis.__fakeWebpw;
  const face = (v) => ({ no: v.no, title: v.title, color: v.color, icon: v.icon, where: v.file, open: v.open });
  (async () => {
    await sleep(2500);
    sdk.getApp('passwords').protected = false;
    sdk.wm.setProtected = () => {};
    const es = sdk.t('passwords.vaults.first') === 'Personal';
    const main = V.add(0, es ? 'Personal' : 'Home', '#0a84ff', 'person', es ? 'Personal.kdbx' : 'Home.kdbx', '~/Contraseñas', { open: true, items: [E(3, 'Demo Shop', 'ana@example.test', 'internet')] });
    const work = V.add(1, es ? 'Trabajo' : 'Work', '#ff9f0a', 'briefcase', 'Trabajo.kdbx', '~/Trabajo', { open: true, items: [E(4, 'Demo Desk', 'ana.work@example.test', 'internet')] });
    const fam = V.add(2, es ? 'Familia' : 'Family', '#30d158', 'home', 'Familia.kdbx', '~/Familia', { items: [] });
    const Q = (more) => ({ n: 1, kind: 'choose', browser: 'Chrome', name: 'Chrome 2', last: 1, vaults: V.vaults.map(face), ...more });
    W.show(Q());
    await wait('which vault, and that it is for good', () => has(P('web.choose.title', { browser: 'Chrome' })) && has(P('web.choose.fixed', { browser: 'Chrome' })) && !has(P('web.choose.locked')));
    await shot(1, 'which vault');
    await press(fam.title);
    await wait('a locked one: it is opened first', () => has(P('web.choose.locked')) && !W.said.length);
    await shot(2, 'a locked one');
    await press(P('web.choose.go'));
    step('the answer is its number', JSON.stringify(W.said) === JSON.stringify([[1, 'vault', { no: 2 }]]), JSON.stringify(W.said));
    W.show({ n: 2, kind: 'pair', browser: 'Chrome', name: 'Chrome 2', code: '482915', seconds: 120, vaults: [face(work)] });
    await wait('the six digits, with the vault', () => has(P('web.pair.vault', { vault: work.title })));
    await shot(3, 'the six digits');
    W.show(null);
    await again();
    await press(main.title, true);
    await press(work.title);
    await sleep(800);
    await press(P('side.browsers'));
    await wait('every browser, each with its vault', () => has('Chrome') && has('Chrome 2') && has('Firefox') && ids(P('web.uses')).length === 3);
    await shot(4, 'the browsers');
    const b = ids(P('web.remove'));
    at(b[1]); await sleep(600);
    await wait('unlinking one whose vault is locked', () => has(P('web.removeAsk', { browser: 'Chrome 2' })));
    await shot(5, 'unlink');
    // it can't be kept: the row stays, and it is said
    V.errors.unlink = 'failed';
    await press(P('web.unlink'));
    await wait('an unlinking that fails is said, and the browser is still there', () => has(P('web.unlinkBad', { browser: 'Chrome 2' })) && has('Chrome 2'));
    V.errors = {};
    at(ids(P('web.remove'))[1]); await sleep(600);
    await press(P('web.unlink'));
    await wait('and when it is done the row goes', () => !has('Chrome 2') && has('Chrome') && has('Firefox'));
    at(ids(P('web.rename'))[0]); await sleep(600);
    await wait('a name for it', () => has(P('web.renameTitle', { browser: 'Chrome' })));
    for (const c of ' 9') { globalThis.__lordKey(1, 1, c, c, '', 0); await sleep(80); }
    await sleep(300);
    await press(P('save'));
    await sleep(600); step('and it has it', V.links[0].name === 'Chrome 9' && has(V.links[0].name), V.links[0].name);
    // a list that can't be read is never "there are none"
    V.errors.links = 'unreadable';
    V.event({ ev: 'links' });
    await wait('the list can\'t be read: an error with a way to try again', () => has(P('web.err.title')) && has(P('web.err.again')) && !has(P('web.none')) && !has('Firefox'));
    await shot(8, 'unreadable');
    await press(P('web.err.again'));
    step('and it goes on being one', has(P('web.err.title')) && !has(P('web.none')));
    V.errors = {};
    await press(P('web.err.again'));
    await wait('tried again, it is there', () => has('Firefox') && !has(P('web.err.title')));
    // one that ended by itself: said once, and then it is gone
    V.links = [...V.links, { ...L(5, 'Chromium', 2, 9), end: 'gone' }];
    V.event({ ev: 'links' });
    const why = [P('web.ended.gone', { browser: 'Chromium' }), P('web.ended.again')].join(' ');
    await wait('one that isn\'t linked any more: said, with why, and not in the list', () => has(why) && !has('Chromium') && !V.links.some((l) => l.name === 'Chromium'));
    await shot(9, 'ended');
    // a new password for the vault: what becomes of its browsers
    V.answers.prepare = { ok: true };
    V.lock(main); await sleep(300); main.open = true; V.changed(); await again();
    const gear = ids('⚙').pop(); at(gear); await sleep(800);
    const tab = P('file.tab'); if (has(tab)) await press(tab);
    if (!has(P('set.change'))) await press(P('set.tabUnlock'));
    await press(P('set.change'));
    await sleep(800);
    if (has(P('file.continue'))) {
      const f = ids(P('unlock.password')).pop(); if (f) { at(f); await sleep(200); for (const c of 'made up 77') globalThis.__lordKey(1, 1, c, c, '', 0); }
      V.answers.unlock = { ok: true };
      await press(P('file.continue')); await sleep(600);
    }
    await wait('the browsers stay', () => has(P('web.stay')) && has(P('web.see')));
    await shot(7, 'a new password');
    await press(P('cancel'));
    sdk.wm.close(w); await sleep(600); w = 0;
    V.lock(work); V.lock(main); await sleep(400);
    w = sdk.wm.open('passwords'); await sleep(1200); await frame(860);
    sdk.wm.setFrame(w, { x: 40, y: 60, w: 760, h: 600 }); await sleep(500);
    // the window is at another vault: it goes to the one lord-server names, and only when nothing is half done
    const at1 = (v) => has(P('vaults.openIt', { name: v.title }));
    // from: another window in front, as the browser's is; not from: the person is in Passwords already
    let c = 0;
    const asks = (vault, vaults, from = true) => { if (from) { if (!c) c = sdk.wm.open('calculator'); else sdk.wm.focus(c); } globalThis.__lordWebpw({ ev: 'open', browser: 'Chrome', vault, origin: 'https://www.example.com', vaults }); };
    const type = (text) => { for (const x of text) globalThis.__lordKey(1, 1, x, x, '', 0); };
    const said = () => has(P('web.open.locked', { browser: 'Chrome', vault: work.title }));
    await press(main.title);
    await wait('at another vault', () => at1(main) && !at1(work));
    // while a password or a PIN is being typed, the vault under it doesn't change: it is said which one is asked for
    asks(1, [face(work)], false);
    await sleep(1200);
    step('the person is in Passwords: it stays, and says which', at1(main) && at1(work) && said());
    globalThis.__lordWebpw({ ev: 'opened' });
    await shot(11, 'asked while there');
    await press(P('vaults.openIt', { name: work.title }), true);
    await wait('its button goes there', () => at1(work) && !at1(main) && !said());
    await press(P('vaults.all')); await press(main.title);
    await wait('back at the other', () => at1(main) && !at1(work));
    { const f = ids(P('unlock.password')).pop(); if (f) at(f); await sleep(200); type('half'); await sleep(300); }
    asks(1, [face(work)]);
    globalThis.__lordWebpw({ ev: 'opened' });
    await sleep(1200);
    step('half typed: it stays, and what was typed is there', at1(main) && at1(work) && said() && !has(P('unlock.password')));
    await shot(12, 'asked while typing');
    { const f = nodes((n) => n.id && n.id === lord.focused?.()).pop(); if (f) at(f); }
    for (let i = 0; i < 4; i++) { globalThis.__lordKey(14, 1, 'Backspace', '', 'Backspace', 0); await sleep(60); }
    await sleep(600);
    step('and with it erased it doesn\'t go by itself', at1(main) && at1(work));
    await press(P('vaults.all')); await press(work.title);
    await wait('opened by the person: nothing more to say', () => at1(work) && !at1(main) && !said());
    await press(P('vaults.all')); await press(main.title);
    await wait('at another vault, once more', () => at1(main) && !at1(work));
    asks(1, [face(work)]);
    await wait('its vault is locked', () => has(P('web.open.locked', { browser: 'Chrome', vault: work.title })));
    await wait('and Passwords is at that one', () => at1(work) && !at1(main));
    await shot(6, 'locked');
    globalThis.__lordWebpw({ ev: 'opened' });
    V.errors.list = 'failed';
    asks(7);
    await sleep(1200);
    step('the list can\'t be read: it isn\'t said that it was taken out', at1(work) && !has(P('web.ended.removed', { browser: 'Chrome' })) && has(P('vaults.failed')));
    V.errors = {};
    globalThis.__lordWebpw({ ev: 'opened' });
    asks(7);
    await wait('one that is not in the list: said, and no other is offered', () => has(P('web.ended.removed', { browser: 'Chrome' })) && !at1(work) && !at1(main) && !has(P('vaults.choose')));
    globalThis.__lordWebpw({ ev: 'opened' });
    await shot(10, 'not in the list');
    await press(P('close'));
    await sleep(600);
    step('closed, and the next time it starts as always', !sdk.windows.get().some((x) => x.id === w));
    w = 0; main.open = true; V.changed(); await again();
    if (!has(P('side.browsers'))) await press(main.title, true);
    await wait('the one used last', () => has(P('side.browsers')));
    globalThis.__lordKey(49, 1, 'n', '', 'n', 16); globalThis.__lordKey(49, 0, 'n', '', '', 0); await sleep(700);
    if (!has(P('edit.save')) && !has(P('save'))) step('writing a new one', false);
    asks(1, [face(work)]);
    await sleep(1200);
    step('what is being written stays', !at1(work) && has(P('cancel')) && said());
    globalThis.__lordWebpw({ ev: 'opened' });
    await press(P('cancel'));
    await wait('and when it is closed the window goes there', () => at1(work));
    log('done');
  })().catch((e) => step(`the scene ended with ${e && e.message}\n${e && e.stack}`, false));
})();
