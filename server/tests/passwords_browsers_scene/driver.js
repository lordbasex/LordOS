// driver.js — goes after the theme bundle in tests/app_scene_headless.sh passwords_browsers_scene: Passwords → Browsers and sites with
// several vaults (apps/passwords/Browsers.jsx, docs/PASSWORDS-BROWSER.md "Several vaults"), over made-up ones:
//   1 one vault, as before    2 the first of three, with the ticks    3 another vault's page    4 the first one, narrow    5 no browser linked
// What is ticked is asked of both vaults, in that order; a locked one has a switch only to untick it; what a hostile vault answers doesn't break the page.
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
  const frame = async (width) => { sdk.wm.setFrame(w, { x: Math.round((lord.screen.width - width) / 2), y: 50, w: width, h: 700 }); await sleep(500); };
  const again = async () => { if (w) { sdk.wm.close(w); await sleep(600); } w = sdk.wm.open('passwords'); await sleep(1200); await frame(1080); };
  const now = Math.floor(Date.now() / 1000), B = (n, name, more) => ({ id: String(n).repeat(16), name, created: now - 86400 * n, used: now, off: false, each: false, apart: false, with: [], sites: [], ...more });
  const kept = { 0: [B(1, 'Firefox', { sites: [{ origin: 'https://www.example.com', title: 'Demo Shop', user: 'ana@example.test', at: now - 600 }] }), B(2, 'Chromium')], 1: [], 2: [] };
  V.answers['web-list'] = (q, no) => (no === 3 ? { ok: true, browsers: 'x', never: 7 } : { ok: true, suffixes: true, browsers: kept[no] || [], never: [], done: no ? [] : [{ at: now - 600, browser: 'Firefox', what: 'fill', origin: 'https://www.example.com', title: 'Demo Shop', user: 'ana@example.test' }] });
  V.answers['web-set'] = (q, no) => { Object.assign(kept[no].find((b) => b.id === q.id), q); return { ok: true }; };
  V.answers['web-link'] = (q, no) => { kept[no].push(B(1, q.name, { id: q.id })); return { ok: true }; };
  V.answers['web-remove'] = (q, no) => { kept[no] = kept[no].filter((b) => b.id !== q.id); return { ok: true }; };
  const asked = (...ops) => V.reqs.filter((q) => ops.includes(q.op)).map((q) => `${q.op}@${q.vault}`).join(' ');
  (async () => {
    await sleep(2500);
    sdk.getApp('passwords').protected = false;
    sdk.wm.setProtected = () => {};
    V.add(0, '', '', '', 'Passwords.kdbx', '~/Passwords', { open: true, items: [E(3, 'Demo Shop', 'ana@example.test', 'internet')] });
    await again();
    await press(P('side.browsers'));
    await wait('one vault: nothing of others', () => has('Firefox') && has('Chromium') && !has(P('web.use')));
    await shot(1, 'one vault');
    const work = V.add(1, 'Work', '#ff9f0a', 'briefcase', 'Work.kdbx', '~/Work', { open: true, items: [E(4, 'Demo Desk', 'ana.work@example.test', 'internet')] });
    V.add(2, 'Family', '#30d158', 'home', 'Family.kdbx', '~/Family', { items: [] });
    V.add(3, 'Odd', '#ff453a', 'archive', 'Odd.kdbx', '~/Odd', { open: true, items: [] });
    V.changed();
    await sleep(1500);
    if (!has(P('web.use'))) await press(P('side.browsers'));
    await wait('which vaults each may use, and through which they are linked', () => ids(P('web.use')).length === 2 && has(P('web.linkedTo', { vault: P('vaults.first') })) && has('Work') && has('Family'));
    await wait('one that is locked says so, and has no switch', () => has(P('vaults.state.locked')));
    // of the first browser's rows
    step('a switch for Work', await flip('Work'));
    await wait('ticked in that vault and then in the first one\'s list', () => asked('web-link', 'web-set') === 'web-link@1 web-set@0' && JSON.stringify(kept[0][0].with) === '[1]' && kept[1].length === 1);
    await shot(2, 'the ticks');
    step('and its switch again', await flip('Work'));
    await wait('unticked: the first one\'s word goes first', () => asked('web-link', 'web-set', 'web-remove') === 'web-link@1 web-set@0 web-set@0 web-remove@1' && !kept[0][0].with.length && !kept[1].length, asked('web-link', 'web-set', 'web-remove'));
    kept[0][0].with = [2, 9];
    V.changed(); V.lock(V.vaults[3]);
    await sleep(1200);
    await wait('one that went from the list isn\'t ticked any more', () => JSON.stringify(kept[0][0].with) === '[2]');
    step('a locked one that was ticked can be unticked', await flip('Family'));
    await wait('by the first one\'s word alone', () => !kept[0][0].with.length && !V.reqs.some((q) => q.op === 'web-remove' && q.vault === 2));
    await frame(620);
    await shot(4, 'narrow');
    await frame(1080);
    kept[0][0].with = [1];
    kept[1].push(B(1, 'Firefox', { sites: [{ origin: 'https://desk.example.com', title: 'Demo Desk', user: 'ana.work@example.test', at: now - 60 }] }), B(7, 'Gone'));
    await press(P('vaults.first'), true);
    await press('Work');
    await sleep(800);
    await press(P('side.browsers'));
    await wait('another vault: what was allowed in it, and no way to unlink there', () => has(P('web.here', { vault: P('vaults.first') })) && has('desk.example.com') && !has(P('web.remove')));
    await wait('one unlinked while it was locked goes from here too', () => !has('Gone') && kept[1].length === 1);
    await shot(3, 'another vault');
    step('its items are its own', work.items.length === 1);
    kept[0] = [];
    await again();
    await press(P('side.browsers'));
    await wait('none linked: how to', () => has(P('web.none')) && has(P('web.noneHint')));
    await shot(5, 'none');
    log('done');
  })().catch((e) => step(`the scene ended with ${e && e.message}\n${e && e.stack}`, false));
})();
