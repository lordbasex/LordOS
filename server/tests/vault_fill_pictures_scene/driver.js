// driver.js — goes after the theme bundle in tests/app_scene_headless.sh vault_fill_pictures_scene (docs/PASSWORDS-VAULTS.md 6, V6): what the person sees when a
// password is filled or saved with one vault and with several, over made-up ones:
//   1 one vault, as always        2 two, with items for that server in both      3 the one picked was locked     4 one that doesn't answer
//   5 saving, one vault           6 saving, two: where                            7 it was locked: not saved      8 none open
//   14 and 15 a long name in a sign-in's list and in where to save it
//   13 long names: the title and the user name are cut, the vault's isn't
//   9 a sign-in's list, two      10 one of them was locked                        11 saving a sign-in: where      12 it was locked: not saved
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
  const lang = sdk.settings.get().language || 'en';
  const LONG = { de: ['Gemeinsame Familienpasswörter', 'Verwaltungsoberfläche der Buchhaltungsserver im Rechenzentrum Frankfurt am Main, Gebäude 4 (10.0.0.20)'],
    ar: ['كلمات مرور العائلة المشتركة', 'لوحة إدارة خوادم المحاسبة في مركز البيانات الرئيسي في المبنى الرابع من المقر القديم للشركة (10.0.0.20)'],
    es: ['Contraseñas compartidas en casa', 'Panel de administración de los servidores de contabilidad del centro de datos, edificio 4 (10.0.0.20)'] }[lang]
    || ['Passwords shared by the family', 'Management panel of the accounting servers in the main data centre, building four (10.0.0.20)'];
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
    // ---- filling ----
    one();
    await asks('ana@10.0.0.20');
    await press(t('terminal.secret.usePasswords'));
    await wait('one vault: no name beside its items', () => has('web-01 (10.0.0.20)') && !has('Personal'));
    step('and nothing is hidden', !hidden('web-01 (10.0.0.20)'));
    await shot(1, 'one vault, as always');
    await press('web-01 (10.0.0.20)');
    step('asked as with one vault', called('fill')[1] === 'main');
    await cancel();
    two();
    await asks('deploy@10.0.0.20');
    await press(t('terminal.secret.usePasswords'));
    await wait('two: the items of both, each with its vault', () => ids('web-01 (10.0.0.20)').length === 2 && has('Personal') && has('Trabajo') && !has('Familia'));
    step('black in a picture of the screen', hidden('Trabajo') && hidden('web-01 (10.0.0.20)'));
    await shot(2, 'two, in both');
    F.lock(1);
    await press('web-01 (10.0.0.20)', 1);
    await wait('locked meanwhile: which one, and nothing was filled in', () => has(t('passwords.fill.locked', { name: 'Trabajo' })) && ids('web-01 (10.0.0.20)').length === 1);
    step('it was asked of the vault of the one pressed, in the opening it was listed in', called('fill')[1] === 1 && called('fill')[3] > 100);
    step('its name is black too', hidden(t('passwords.fill.locked', { name: 'Trabajo' })));
    await shot(3, 'the one picked was locked');
    two(); F.late = [1];
    await press(t('terminal.secret.usePasswords')); await press(t('terminal.secret.usePasswords'));
    await wait('one that doesn\'t answer is named', () => has(t('passwords.fill.late', { name: 'Trabajo' })) && has(t('terminal.secret.retry')));
    await shot(4, 'one that does not answer');
    F.late = [];
    await press(t('terminal.secret.retry'));
    await press('web-01 (10.0.0.20)', 1);
    await wait('filled in', () => !has(t('terminal.secret.usePasswords')));
    await cancel();
    two();
    F.vaults[1].name = LONG[0];
    const kept = F.items;
    F.items = [{ ...kept[0], vault: 1, title: LONG[1], sub: 'verwaltung.buchhaltung.rechenzentrum@intern.example.test' }, { ...kept[4], sub: '' }, kept[0]];
    await asks('ana@10.0.0.20');
    await press(t('terminal.secret.usePasswords'));
    await wait('long names', () => ids(LONG[0]).length === 2 && has(LONG[1]));
    await sleep(300);                                 // the layout of the frame after
    const [a, b] = ids(LONG[0]).map(box), title = box(ids(LONG[1])[0]);
    step('the vault\'s name is whole', Math.abs(a[2] - b[2]) < 1 && a[0] >= 200 && a[0] + a[2] <= 1080 && a[2] < 236, `${a} ${b}`);
    step('and the title is still there, cut', title[2] > 200 && title[2] < 620, `${title}`);
    await shot(13, 'long names');
    F.items = kept;
    await cancel();
    // ---- saving ----
    one();
    await asks('ana@10.0.0.31');
    await types();
    step('one vault: nothing new is asked', !has(t('passwords.fill.saveIn')));
    await shot(5, 'saving, one vault');
    await press(t('terminal.save.save'));
    step('saved as with one', called('save')[1] === -1 && !has(t('terminal.save.save')));
    await cancel();
    two(1);
    await asks('ana@10.0.0.32');
    await types();
    await wait('two: where', () => has(t('passwords.fill.saveIn')) && has('Trabajo') && has('Personal') && !has('Familia'));
    const x = (s) => box(ids(s)[0])[0];
    step('the last one used is first', sdk.direction() === 'rtl' ? x('Trabajo') > x('Personal') : x('Trabajo') < x('Personal'));
    step('black in a picture of the screen', hidden('Trabajo') && hidden(t('terminal.save.save')));
    await shot(6, 'saving, two');
    F.lock(1);
    await press(t('terminal.save.save'));
    await wait('it was locked: said, and it wasn\'t saved', () => has(t('passwords.fill.notSaved', { name: 'Trabajo' })) && called('save')[1] === 1);
    const n = F.calls.length;
    await press(t('terminal.save.save'));
    step('none is chosen for the person', F.calls.filter((c) => c[0] === 'save').length === 2 && has(t('terminal.save.save')), `${n}`);
    await shot(7, 'it was locked');
    F.vaults[1].open = true;
    await wait('unlocked again: it is there, and chosen', () => has('Trabajo'), 30);
    F.lock(1);
    await press(t('terminal.save.save'));
    await wait('and locked again', () => F.calls.filter((c) => c[0] === 'save').length === 3 && !has('Trabajo'));
    await press('Personal');
    await press(t('terminal.save.save'));
    await wait('saved in the other', () => called('save')[1] === 0 && !has(t('terminal.save.save')));
    await cancel();
    two(); F.lock(0); F.lock(1); F.first = false;
    await asks('ana@10.0.0.33');
    await types();
    await wait('none open: which ones there are isn\'t said', () => has(t('terminal.save.locked')) && !has('Personal') && !has('Trabajo'));
    await shot(8, 'none open');
    await press(t('terminal.save.notNow'));
    await cancel();
    sdk.wm.close(w);
    await sleep(500);
    for (const b of [t('terminal.close.close'), t('terminal.close.anyway')]) if (has(b)) await press(b);
    // ---- a sign-in: Files, Connect to Server ----
    F.first = true; two();
    F.items.push({ vault: 0, id: String(8).padStart(32, '0'), title: 'NAS', sub: 'ana', host: 'nas.test', cat: 'network', url: '' }, { vault: 1, id: String(8).padStart(32, '0'), title: 'NAS', sub: 'copias', host: 'nas.test', cat: 'network', url: '' });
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
    await connect();
    await press('🔑');
    await wait('the items of both', () => ids('NAS').length === 2 && has('Trabajo') && has('Personal'));
    step('black in a picture of the screen', hidden('Trabajo') && hidden('NAS'));
    await shot(9, 'a sign-in, two');
    await press('🔑');
    F.vaults[1].name = LONG[0];
    await press('🔑');
    await wait('a long name', () => has(LONG[0]));
    await sleep(300);                                 // the layout of the frame after
    const tag = box(ids(LONG[0])[0]), own = box(ids('Personal')[0]);
    step('it is whole, inside the list', tag[2] > own[2] && tag[2] < 236 && (sdk.direction() === 'rtl' ? Math.abs(tag[0] + tag[2] - own[0] - own[2]) < 1 : Math.abs(tag[0] - own[0]) < 1), `${tag} ${own}`);
    await shot(14, 'a sign-in, a long name');
    await press('🔑');
    F.vaults[1].name = 'Trabajo';
    await press('🔑');
    await wait('the short one again', () => has('Trabajo'));
    F.lock(1);
    await press('NAS', 1);
    await wait('locked: which one', () => has(t('passwords.fill.locked', { name: 'Trabajo' })) && called('field')[1] === 1);
    await shot(10, 'a sign-in, locked');
    await press('NAS');
    await wait('filled in from the other', () => called('field')[1] === 0 && !has(t('passwords.autofill.title')));
    F.items = F.items.filter((e) => e.host !== 'nas.test');
    two();
    F.typed(F.field, 9);
    await sleep(200);
    await press(t('files.net.connect'), -1);
    await wait('saving it: where', () => has(t('passwords.saveOffer.save')) && has(t('passwords.fill.saveIn')) && has('Trabajo'));
    step('black in a picture of the screen', hidden('Trabajo') && hidden(t('passwords.saveOffer.save')));
    await shot(11, 'saving a sign-in, two');
    await press('Trabajo');
    F.lock(1);
    await press(t('passwords.saveOffer.save'));
    await wait('it was locked: said', () => has(t('passwords.fill.notSaved', { name: 'Trabajo' })) && called('keepSave')[1] === 1);
    await wait('and it isn\'t one to choose any more', () => !has('Trabajo') && has('Personal'), 30);
    await shot(12, 'a sign-in, not saved');
    await press('Personal');
    await press(t('passwords.saveOffer.save'));
    await wait('saved in the other', () => called('keepSave')[1] === 0 && !has(t('passwords.saveOffer.save')));
    two();
    F.vaults[1].name = LONG[0];
    F.items.push({ vault: 0, id: String(8).padStart(32, '0'), title: 'NAS', sub: 'ana', host: 'nas.test', cat: 'network', url: '' });
    await connect();
    await press('🔑');
    await press('NAS');
    F.items = F.items.filter((e) => e.host !== 'nas.test');
    F.typed(F.field, 9);
    await sleep(200);
    await press(t('files.net.connect'), -1);
    await wait('where, with a long name', () => has(t('passwords.fill.saveIn')) && has(LONG[0]) && box(ids(LONG[0])[0])[2] < 270);
    await shot(15, 'saving a sign-in, a long name');
    await press(t('passwords.saveOffer.notNow'));
  })().catch((e) => log(`error missing (${e && e.message} ${e && e.stack})`)).then(() => log('done'));
})();
