// driver.js — goes after the theme bundle in tests/app_scene_headless.sh vault_fill_still_scene (docs/PASSWORDS-VAULTS.md 6, V6): a password saved
// from the Terminal in a real lord-vault that is stopped, with every timer of the shell held (pre.js): lord-server's own main loop wakes when
// the 15 s are over (src/main.c, brokerkr_wait) and "late" is told then. Something else of lord-server's may
// wake it a moment later, so this alone doesn't tell that line apart: the time it writes does (15001 ms with it). TMPDIR on a disk, not in memory.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), rt = globalThis.__lordos.require('@lordos/runtime');
  const t = sdk.t, log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ids = (s) => { const out = [], walk = (n, up) => { if (!n) return; if (n.text === s && up && box(up)) out.push(up); for (let c = n.first; c; c = c.next) walk(c, n.id); }; for (const r of rt.hostRoots()) walk(r.node, 0); return out; };
  const has = (s) => ids(s).length > 0;
  const wait = async (what, ok, n = 60) => { for (let i = 0; i < n && !ok(); i++) await sleep(150); step(what, !!ok()); };
  const click = (id) => { const b = box(id), x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, 0); };
  const press = async (s, nth = 0) => { for (let i = 0; i < 40 && !has(s); i++) await sleep(150); const a = ids(s), id = nth < 0 ? a[a.length - 1] : a[nth]; if (!id) { step(`something to press: ${s}`, false); return; } click(id); await sleep(350); };
  const shot = async (n, name) => {
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    step(`shot ${n} ${name}`, !!(r && r.ok !== false));
  };
  const said = []; const real = globalThis.__lordTerm;
  let told = null;
  globalThis.__lordTerm = (sid, type, data) => { if (['saved', 'save', 'secret'].includes(type)) said.push([sid, type, data]); if (type === 'saved' && told) told(data); return real(sid, type, data); };
  const last = (type) => said.filter((x) => x[1] === type).pop();
  const read = (f) => { try { return lord.fs.read(`${lord.fs.home()}/${f}`); } catch (e) { return ''; } };
  (async () => {
    await sleep(2500);
    await sdk.vaultRequest('unlock', { method: 'password', password: 'una clave larga' });
    const at = (await sdk.openVaults()).vaults[0].open;
    const w = sdk.wm.open('terminal');
    sdk.wm.setFrame(w, { x: 140, y: 90, w: 900, h: 560 });
    await sleep(2500);
    const sid = lord.term.list()[0];
    lord.term.write(sid, 'ASK_SLEEP=0.1 bash ~/bin/go ana@10.0.0.31\r');
    await wait('it asks', () => last('secret')?.[2] && has(t('terminal.secret.typeIt')));
    for (const c of ['a', 'b', 'c', '1', '2', '3']) { lord.term.key(sid, c, c, c, 0); await sleep(40); }
    lord.term.key(sid, 'Enter', '\r', 'Enter', 0);
    await wait('it is offered', () => has(t('terminal.save.save')));
    const token = JSON.parse(last('save')[2]).token;
    await sleep(500);
    lord.term.write(sid, 'bash ~/bin/vaults STOP\r');
    await wait('its lord-vault is stopped', () => /^STOP [1-9]/m.test(read('vaults')));
    await sleep(2500);
    const from = Date.now();
    const [word, ms] = await new Promise((ok) => {
      told = (d) => ok([d, Date.now() - from]);
      __guard(() => ok(['nothing', Date.now() - from]), 40000);
      lord.term.saveSecret(sid, token, 0, at);
      __still(true);
    });
    told = null;
    __still(false);
    step('nothing else moved, and "late" was told in time', word === `${token} 0 late` && ms >= 14900 && ms < 15400, `${word}, ${ms} ms`);
    lord.term.write(sid, 'bash ~/bin/vaults CONT\r');
    await wait('and what it answers later ends it', () => last('saved')?.[2] === `${token} 0 ok`, 200);
  })().catch((e) => log(`error missing (${e && e.message} ${e && e.stack})`)).then(() => { __still(false); log('done'); });
})();
