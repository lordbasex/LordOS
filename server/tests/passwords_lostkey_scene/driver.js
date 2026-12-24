// driver.js — goes after the theme bundle in tests/app_scene_headless.sh passwords_lostkey_scene: Passwords → Mail keys over
// a made-up vault where two keys lost their private part and one is whole:
//   1  the page of the lost OpenPGP key, with the list beside it   2  the lost S/MIME one   3  the whole one, as always
// The window is drawn unprotected here (it is a neutral fill in any capture): nothing in it is anybody's.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  // only what hangs from the window now: the number of a node that went is given to another one
  const rt = globalThis.__lordos.require('@lordos/runtime');
  const ids = (s) => { const out = [], walk = (n, up) => { if (!n) return; if (n.text === s && up && box(up)) out.push(up); for (let c = n.first; c; c = c.next) walk(c, n.id); }; for (const r of rt.hostRoots()) walk(r.node, 0); return out; };
  const has = (s) => ids(s).length > 0;
  const click = (id) => { if (!id) { step('something to press', false, [...new Set([...P.texts.values()])].slice(-60).join(' | ').slice(0, 900)); return; }  const b = box(id), x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; for (const t of ['move', 'down', 'up']) globalThis.__lordEvent(t, id, x, y, 0); };
  // a check that waits for it: the page is drawn when the made-up vault has answered
  const wait = async (what, ok) => { for (let i = 0; i < 25 && !ok(); i++) await sleep(200); step(what, ok()); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  (async () => {
    await sleep(2500);
    const t = sdk.t, app = sdk.getApp('passwords');
    app.protected = false;
    sdk.wm.setProtected = () => {};
    const w = sdk.wm.open('passwords');
    await sleep(2500);

    const lw = lord.screen.width, lh = lord.screen.height;
    sdk.wm.setFrame?.(w, { x: Math.round((lw - 1040) / 2), y: Math.round((lh - 640) / 2), w: 1040, h: 640 });
    await sleep(600);
    click(ids(t('passwords.side.mailkeys'))[0]);
    await sleep(700);
    await wait('the list says it, twice', () => ids(t('passwords.mailkeys.lostShort')).length === 2);
    const row = (title) => ids(title)[0];
    click(row('Ana Demo — OpenPGP'));
    await sleep(900);
    await wait('the page says what happened and what to do', () => has(t('passwords.mailkeys.lost')) && has(t('passwords.mailkeys.lostFix')) && has(t('passwords.mailkeys.lostRevoke')));
    await wait('no dots, no copy to export, no revoking, no public key to give', () => !has(t('passwords.mailkeys.copyPublic')) && !has('••••••••••') && !has(t('passwords.mailkeys.backup')) && !has(t('passwords.mailkeys.revoke')));
    await wait('importing and the Trash are there', () => has(t('passwords.mailkeys.import')) && ids(t('passwords.trash.move')).length === 1);
    await shot('OpenPGP');
    click(row('Ana Demo — S/MIME'));
    await sleep(900);
    await wait('S/MIME: who revokes it', () => has(t('passwords.mailkeys.lost')) && has(t('passwords.mailkeys.lostFixSmime')) && !has(t('passwords.mailkeys.lostRevoke')));
    await shot('S/MIME');
    click(row('Trabajo Demo — OpenPGP'));
    await sleep(900);
    await wait('a whole key is as always', () => has('••••••••••') && has(t('passwords.mailkeys.backup')) && has(t('passwords.mailkeys.revoke')) && !has(t('passwords.mailkeys.lost')));
    await shot('whole');
  })().catch((e) => log(`error missing (${e && e.message})`)).then(() => log('done'));
})();
