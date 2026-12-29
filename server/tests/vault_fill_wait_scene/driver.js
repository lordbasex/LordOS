// driver.js — goes after the theme bundle in tests/app_scene_headless.sh vault_fill_wait_scene (docs/PASSWORDS-VAULTS.md 6, V6): one open of several, a vault that
// is long to answer, somebody else who comes to look, and an answer that is about another offer. Over the made-up vaults of vault_fill_pictures_scene:
//   16 one open of several, to fill in    17 and to save          18 no answer yet: it may be saved      19 another one chosen: it may be in both
//   20 somebody comes to look             21 a fill with no answer                22 a sign-in with no answer yet      23 the same with one vault
//   24 lord-server couldn't look          25 somebody comes with the list open: why there are fewer      26 two in a row with no answer
//   27 the same in a sign-in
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
  const F = globalThis.__fill;
  const one = () => { F.single = true; F.vaults = [{ no: 0, name: 'Personal', open: true }]; };
  const two = (save = 0) => { F.single = false; F.save = save; F.late = []; F.vaults = [{ no: 0, name: 'Personal', open: true }, { no: 1, name: 'Trabajo', open: true }, { no: 2, name: 'Familia', open: false }]; };
  const mine = () => { const up = new Map(); const walk = (n, p) => { for (let c = n && n.first; c; c = c.next) { up.set(c.id, p || globalThis.__protected.has(c.id)); walk(c, up.get(c.id)); } }; for (const r of rt.hostRoots()) walk(r.node, false); return up; };
  // every place that says it is black for whoever sees or captures the screen
  const hidden = (s) => { const up = mine(), a = ids(s); return a.length > 0 && a.every((id) => up.get(id)); };
  const called = (k) => F.calls.filter((c) => c[0] === k).pop();
  let sid = 0;
  const cancel = async () => { lord.term.write(sid, '\x03'); await sleep(500); lord.term.write(sid, 'clear\r'); await sleep(400); };
  const asks = async (who) => { lord.term.write(sid, `bash ~/bin/go ${who}\r`); await wait(`a password is asked for ${who}`, () => has(t('terminal.secret.usePasswords'))); };
  const types = async () => { for (const c of 'demo-1234') { lord.term.key(sid, c, c, c, 0); await sleep(20); } lord.term.key(sid, 'Enter', '\r', 'Enter', 0); await wait('it is offered', () => has(t('terminal.save.save'))); };
  (async () => {
    await sleep(2500);
    const w = sdk.wm.open('terminal');
    sdk.wm.setFrame(w, { x: 190, y: 90, w: 900, h: 540 });
    await sleep(2200);
    sid = lord.term.list()[0];
    // ---- one open of several, and not the first ----
    two(); F.lock(0);
    await asks('deploy@10.0.0.20');
    await press(t('terminal.secret.usePasswords'));
    await wait('one open of several: its name is beside its items', () => has('web-01 (10.0.0.20)') && has('Trabajo') && !has('Personal'));
    await shot(16, 'one open of several');
    // somebody comes to look: the list closes
    F.watched = true;
    globalThis.__lordRemote('[{"ip":"192.0.2.7","user":"ana"}]');
    await wait('somebody comes: the open list closes', () => !has('web-01 (10.0.0.20)') && !has('Trabajo') && has(t('terminal.secret.usePasswords')));
    step('and why is said', has(t('passwords.fill.watched')));
    await shot(25, 'why there are fewer');
    F.watched = false;
    globalThis.__lordRemote('[]');
    await wait('not once they leave', () => !has(t('passwords.fill.watched')));
    await press(t('terminal.secret.usePasswords'));
    F.word = 'watched';
    await press('web-01 (10.0.0.20)');
    await wait('somebody came before the answer: said as that', () => has(t('passwords.fill.watched')) && !has(t('passwords.fill.locked', { name: 'Trabajo' })));
    await press(t('terminal.secret.usePasswords')); await press(t('terminal.secret.usePasswords'));
    F.word = 'late';
    await press('web-01 (10.0.0.20)');
    await wait('no answer: said, and which', () => has(t('passwords.fill.noAnswer', { name: 'Trabajo' })));
    await shot(21, 'a fill with no answer');
    F.word = 'ok';
    F.broken = true;
    await press(t('terminal.secret.usePasswords')); await press(t('terminal.secret.usePasswords'));
    await wait('it couldn\'t look: said, and not as one vault', () => has(t('passwords.fill.notLooked')) && has(t('terminal.secret.retry')) && !F.calls.includes('list'));
    await shot(24, 'it could not look');
    F.broken = false;
    await press(t('terminal.secret.retry'));
    await wait('again', () => has('web-01 (10.0.0.20)'));
    await cancel();
    // ---- saving ----
    await asks('ana@10.0.0.41');
    await types();
    await wait('one open of several: where it goes', () => has(t('passwords.fill.saveIn')) && has('Trabajo') && !has('Personal'));
    await shot(17, 'saving, one open of several');
    globalThis.__lordTerm(sid, 'saved', '4000000000 1 ok');
    await sleep(500);
    step('the answer to another offer doesn\'t close this one', has(t('terminal.save.save')) && has(t('passwords.fill.saveIn')));
    globalThis.__lordTerm(sid, 'saved', '4000000000 1 locked');
    await sleep(500);
    step('nor says anything of it in the bar', !has(t('passwords.fill.notSaved', { name: 'Trabajo' })));
    F.vaults[0].open = true;
    F.saves = 'late';
    await press(t('terminal.save.save'));
    await wait('no answer yet: it may be saved', () => has(t('passwords.fill.mayBeSaved', { name: 'Trabajo' })) && !has(t('terminal.save.failed')));
    const first = called('save');
    step('sent with the opening it was seen in', first[1] === 1 && first[3] > 100);
    await shot(18, 'no answer yet');
    await press(t('terminal.save.save'));
    await sleep(300);
    step('it can be sent again', F.calls.filter((c) => c[0] === 'save').length === 2 && called('save')[2] === first[2]);
    globalThis.__lordTerm(sid, 'saved', `${first[2]} 1 locked`);
    await wait('locked in the end: said', () => has(t('passwords.fill.notSaved', { name: 'Trabajo' })) && has('Personal'));
    await wait('and it is there again', () => has(t('terminal.save.save')) && has('Trabajo'), 30);
    await press(t('terminal.save.save'));
    await wait('sent again', () => has(t('passwords.fill.mayBeSaved', { name: 'Trabajo' })));
    await press('Personal');
    await wait('another one chosen: it may be in both', () => has(t('passwords.fill.both', { name: 'Trabajo' })) && !has(t('passwords.fill.mayBeSaved', { name: 'Trabajo' })));
    await shot(19, 'it may be in both');
    await press(t('terminal.save.save'));
    await wait('nor that one: both are said', () => called('save')[1] === 0 && has(t('passwords.fill.both', { name: 'Trabajo' })) && has(t('passwords.fill.mayBeSaved', { name: 'Personal' })));
    await shot(26, 'two in a row with no answer');
    F.watched = true;
    globalThis.__lordRemote('[{"ip":"192.0.2.7","user":"ana"}]');
    await wait('somebody comes: no vault is named to choose', () => has(t('passwords.fill.watched')) && !has('Personal') && !has('Trabajo') && !has(t('terminal.save.locked')));
    await shot(20, 'somebody else sees the screen');
    const sent = F.calls.filter((c) => c[0] === 'save').length;
    await press(t('terminal.save.save'));
    await sleep(500);
    step('and saving it then goes to none, the first one neither', F.calls.filter((c) => c[0] === 'save').length === sent && has(t('passwords.fill.watched')));
    F.watched = false;
    globalThis.__lordRemote('[]');
    await wait('alone again', () => has('Personal') && !has(t('passwords.fill.watched')), 30);
    await press(t('terminal.save.save'));
    await sleep(300);
    step('and the one chosen before is chosen', called('save')[1] === 0 && F.calls.filter((c) => c[0] === 'save').length === sent + 1);
    globalThis.__lordTerm(sid, 'saved', `${first[2]} 1 ok`);
    await wait('the late answer ends it', () => !has(t('terminal.save.save')));
    F.saves = 'ok';
    await cancel();
    // the screen locks, with one vault too
    one();
    await asks('ana@10.0.0.42');
    await types();
    globalThis.__lordTerm(sid, 'saved', '0 -1 over');
    await wait('the screen locked: the offer ends', () => !has(t('terminal.save.save')));
    await cancel();
    sdk.wm.close(w);
    await sleep(500);
    for (const b of [t('terminal.close.close'), t('terminal.close.anyway')]) if (has(b)) await press(b);
    // ---- a sign-in: Files, Connect to Server ----
    const f = sdk.wm.open('files', { new: true, args: { path: `${lord.fs.home()}/Proyectos` } });
    sdk.wm.setFrame(f, { x: 140, y: 60, w: 1000, h: 640 });
    await sleep(1500);
    const connect = async () => {
      const it = (sdk.appMenus.get()[f] || []).flatMap((m) => m.items || []).find((i) => i && i.label === t('files.menu.connect'));
      if (!it) { step('Connect to Server', false); return; }
      it.onClick();
      await sleep(600);
      for (const c of 'sftp://nas.test') { globalThis.__lordKey(30, 1, c, c, c, 0); globalThis.__lordKey(30, 0, c, '', '', 0); await sleep(10); }
      await sleep(200);
      globalThis.__lordKey(28, 1, 'Enter', '', 'Enter', 0); globalThis.__lordKey(28, 0, 'Enter', '', '', 0);
      await wait('the sign-in', () => has(t('files.net.connectTo', { name: 'nas.test' })) && has('🔑'));
    };
    const NAS = { vault: 0, id: String(8).padStart(32, '0'), title: 'NAS', sub: 'ana', host: 'nas.test', cat: 'network', url: '' };
    const offer = async () => {          // a password typed, taken by the server
      F.items.push(NAS);
      await connect();
      await press('🔑');
      await press('NAS');
      F.items = F.items.filter((e) => e.host !== 'nas.test');
      F.typed(F.field, 9);
      await sleep(200);
      await press(t('files.net.connect'), -1);
      await wait('it is offered', () => has(t('passwords.saveOffer.save')));
    };
    two();
    F.items.push(NAS);
    await connect();
    await press('🔑');
    await wait('the list of a sign-in', () => has('NAS') && has('Personal'));
    F.watched = true;
    globalThis.__lordRemote('[{"ip":"192.0.2.7","user":"ana"}]');
    await wait('somebody comes: it closes', () => !has('NAS'));
    await press('🔑');
    await wait('opened again: why there are fewer', () => has(t('passwords.fill.watched')) && !has('Trabajo'));
    await shot(27, 'a sign-in, why there are fewer');
    F.watched = false;
    globalThis.__lordRemote('[]');
    F.items = F.items.filter((e) => e.host !== 'nas.test');
    await press('🔑');
    await press(t('files.cancel'), -1);
    await sleep(400);
    await offer();
    F.hold = true;
    await press(t('passwords.saveOffer.save'));
    await wait('no answer yet: it may be saved', () => has(t('passwords.fill.mayBeSaved', { name: 'Personal' })) && !has(t('passwords.saveOffer.failed')), 120);
    await shot(22, 'a sign-in with no answer yet');
    const id = called('keepSave')[2];
    await press(t('passwords.saveOffer.save'));
    step('sent again it is the same item', /^[0-9a-f]{32}$/.test(id) && called('keepSave')[2] === id && F.calls.filter((c) => c[0] === 'keepSave').length === 2);
    F.say('ok');
    await wait('the answer that comes later ends it', () => !has(t('passwords.saveOffer.save')));
    one();
    F.items.push({ vault: 0, id: String(9).padStart(32, '0'), title: 'otro', sub: '', host: 'x.test', cat: 'network', url: '' });
    await offer();
    await press(t('passwords.saveOffer.save'));
    await wait('one vault: the same', () => has(t('passwords.saveOffer.waiting')) && !has(t('passwords.saveOffer.failed')), 120);
    step('without a name', !has('Personal') && !has(t('passwords.fill.saveIn')) && called('keepSave')[1] === undefined && called('keepSave')[2] !== id);
    await shot(23, 'one vault, no answer yet');
    F.say('ok');
    await wait('and it ends', () => !has(t('passwords.saveOffer.save')));
  })().catch((e) => log(`error missing (${e && e.message} ${e && e.stack})`)).then(() => log('done'));
})();
