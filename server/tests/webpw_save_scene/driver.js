// driver.js — goes after the theme bundle in tests/app_scene_headless.sh webpw_save_scene: LordOS's question "Save this account?"
// (sdk/webpwprompt.jsx, docs/PASSWORDS-BROWSER.md "The category"), over a made-up one:
//   1 as it opens    2 the list open    3 another category chosen    4 an account that is there already    5 a vault with odd names, at the end of its list
// The keyboard and the pointer choose and never save; Escape closes the list before the question. Run it in ar too, and with
// SCENE_SIZE=800x600 (a small screen).
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), rt = globalThis.__lordos.require('@lordos/runtime');
  const W = globalThis.__fakeWebpw, t = sdk.t, P = (k, p) => t(`passwords.${k}`, p);
  const log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${ok || !extra ? '' : ` (${extra})`}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ids = (s) => { const out = [], walk = (n, up) => { if (!n) return; if (n.text === s && up && box(up)) out.push(up); for (let c = n.first; c; c = c.next) walk(c, n.id || up); }; for (const r of rt.hostRoots()) walk(r.node, 0); return out; };
  const has = (s) => ids(s).length > 0, answers = () => W.said.length;
  const at = async (s) => { const id = ids(s).pop(); if (!id) { step(`something to press: ${s}`, false); return; } const b = box(id); for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, b[0] + b[2] / 2, b[1] + b[3] / 2, 0); await sleep(400); };
  const key = async (...keys) => { for (const k of keys) { globalThis.__lordKey(1, 1, k, '', '', 0); globalThis.__lordKey(1, 0, k, '', '', 0); await sleep(120); } await sleep(200); };
  const shot = async (n, name) => {
    await sleep(700);
    let ok = false;
    try { const id = await sdk.media.screenshot('screenshots'), r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null; ok = !!(r && r.ok !== false); } catch (e) { log(`shot ${n} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  const site = 'https://www.example.com', id = (n) => String(n).repeat(32);
  const own = [{ id: 'umf1', name: 'Clientes', icon: 'briefcase', color: '#bf5af2' }, { id: 'umf2', name: 'Tiendas', icon: 'card', color: '#ff375f', parent: 'internet' }, { id: 'umf3', name: 'Casa', icon: 'folder', color: '#30d158' }];
  const Q = (more) => ({ n: 1, kind: 'save', browser: 'Firefox', origin: site, user: 'ana@example.com', status: 'new', matches: [], cats: own, ...more });
  const inside = () => { const b = box(ids(P('web.save.save'))[0] || ids(P('web.save.update'))[0]); return b && b[1] + b[3] <= lord.screen.height && b[0] >= 0 && b[0] + b[2] <= lord.screen.width; };
  (async () => {
    await sleep(2500);
    W.show(Q());
    await sleep(600);
    step('"Internet", and nothing to do about it', has(P('cat.internet')) && has(P('web.save.category')) && !has(P('cat.finance')));
    await shot(1, 'as it opens');
    await at(P('cat.internet'));
    step('the built-in ones and the person\'s, each under its own', has(P('cat.general')) && has('Tiendas') && has('Clientes') && ids('Tiendas').length === 1);
    step('the buttons are still in sight', inside());
    await shot(2, 'the list open');
    await key('Escape');
    step('Escape closes the list, not the question', !has(P('cat.general')) && has(P('web.save.save')) && !answers());
    await at(P('cat.internet'));
    await at('Tiendas');
    step('one is chosen, and nothing is answered', has('Tiendas') && !has(P('cat.general')) && !answers());
    await shot(3, 'another one chosen');
    await at(P('web.save.save'));
    step('Save says it', JSON.stringify(W.said) === JSON.stringify([[1, 'save', { cat: 'umf2' }]]), JSON.stringify(W.said));
    W.show(Q({ n: 2 }));
    await sleep(500);
    await at(P('web.save.save'));
    step('the next one starts at "Internet" again', JSON.stringify(W.said) === JSON.stringify([[2, 'save', { cat: 'internet' }]]), JSON.stringify(W.said));
    W.show(Q({ n: 3 }));
    await sleep(500);
    await at(P('cat.internet'));
    await key('ArrowUp', 'Enter');
    step('the keyboard: up, and Enter chooses without saving', has(P('cat.general')) && !answers(), JSON.stringify(W.said));
    await key('ArrowDown', 'End', 'Enter');
    step('and down to the last one', has('Casa') && !answers());
    await key('Escape');
    step('Escape with the list closed: not now', JSON.stringify(W.said.map((x) => x[1])) === '["cancel"]', JSON.stringify(W.said));
    W.show(Q({ n: 4, status: 'changed', matches: [{ id: id('a'), rev: id('1'), title: 'Demo Shop', user: 'ana@example.com', host: 'www.example.com', kind: 'exact', cat: 'umf2' }] }));
    await sleep(500);
    step('an account that is there: its category said, and not asked', has('Tiendas') && !has(P('web.save.category')) && !has(P('cat.internet')));
    await shot(4, 'an account that is there');
    await at(P('web.save.anew'));
    step('as a new one: the first question for it, at "Internet"', has(P('web.save.category')) && has(P('cat.internet')) && has(P('web.back')) && !answers(), JSON.stringify(W.said));
    await at(P('web.back'));
    step('and back', has(P('web.save.update')) && !has(P('web.save.category')) && !answers());
    await at(P('web.save.anew')); await at(P('cat.internet')); await at('Clientes'); await at(P('web.save.save'));
    step('saved where they said', JSON.stringify(W.said) === JSON.stringify([[4, 'save', { cat: 'umf1' }]]), JSON.stringify(W.said));
    const odd = Array.from({ length: 200 }, (_, i) => ({ id: `x${i}`, name: `Carpeta ${i + 1}`, icon: 'folder', color: '#8e8e93' }));
    odd[198] = { id: 'x198', name: 'Banco\n\u202eoguls \u0007'.repeat(20), icon: 'nothing', color: 'url(x)' };
    odd[199] = { id: 'x199', name: '', icon: 7, color: null, parent: 'x199' };
    W.show(Q({ n: 5, cats: [{ id: 'internet', name: 'Other' }, ...odd, 7, null, { name: 'x' }] }));
    await sleep(500);
    await at(P('cat.internet'));
    await key('End');
    await sleep(400);
    step('200 more, two of them odd: one line each', has('?') && !has('Other') && inside());
    await shot(5, 'odd names');
    log('done');
  })().catch((e) => step(`the scene ended with ${e && e.message}\n${e && e.stack}`, false));
})();
