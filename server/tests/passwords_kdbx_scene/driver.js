// driver.js — goes after the theme bundle in tests/app_scene_headless.sh passwords_kdbx_scene: the vault as a file of the
// person's (apps/passwords/VaultFile.jsx, docs/PASSWORDS-KDBX.md), over a made-up lord-vault; each picture is a state:
//   1 the first run: where it goes    2 locked, in a folder of theirs     3 its disk isn't connected    4 Settings → File of a .kdbx
//   5 changes that wait               6 both sides changed an item        7 taking a security key off   8 today's vault: the offer
//   9 converting: where              10 converting: the keys              11 converted                   12 the vault from before
// What is asked of lord-vault is checked too. The window is drawn unprotected here: nothing in it is anybody's.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), rt = globalThis.__lordos.require('@lordos/runtime');
  const V = globalThis.__fakeVault, t = sdk.t;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ids = (s) => { const out = [], walk = (n, up) => { if (!n) return; if (n.text === s && up && box(up)) out.push(up); for (let c = n.first; c; c = c.next) walk(c, n.id); }; for (const r of rt.hostRoots()) walk(r.node, 0); return out; };
  const has = (s) => ids(s).length > 0;
  const F = (k, p) => t(`passwords.file.${k}`, p);
  const wait = async (what, ok) => { for (let i = 0; i < 25 && !ok(); i++) await sleep(200); step(what, ok()); };
  const press = async (s, last) => { for (let i = 0; i < 20 && !has(s); i++) await sleep(200); const a = ids(s), id = last ? a[a.length - 1] : a[0]; if (!id) { step(`something to press: ${s}`, false); return; } const b = box(id), x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, 0); await sleep(500); };
  const type = async (placeholder, text) => { for (let i = 0; i < 20 && !has(placeholder); i++) await sleep(200); const id = ids(placeholder).pop(); if (!id) return; const b = box(id); for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, b[0] + 20, b[1] + b[3] / 2, 0); await sleep(200); for (const c of text) { globalThis.__lordKey(30, 1, c, c, c, 0); await sleep(12); globalThis.__lordKey(30, 0, c, '', '', 0); await sleep(12); } await sleep(300); };
  // the group of the recovery key that is asked for, typed back
  const typeBack = async (code) => { const g = code.split('-'), n = g.findIndex((_, i) => has(t('safes.recovery.type', { n: i + 1 }))); step('a group of it is asked for', n >= 0); if (n >= 0) await type('XXXXX', g[n]); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(800);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  const now = Math.floor(Date.now() / 1000);
  const slots = (kdbx) => [{ id: '0000006d61696e00', type: 'password', created: now, m: 65536, t: 9, ...(kdbx ? { main: true } : {}) }, { id: 'aa', type: 'fido', label: 'YubiKey azul', created: now }, { id: 'bb', type: 'fido', label: 'YubiKey de repuesto', created: now }, { id: 'cc', type: 'recovery', created: now }];
  const kdbx = (extra, place) => ({ exists: true, unlocked: true, count: 4, autolock: 300, places: true, format: 'kdbx', mainKey: 'password', kdf: { alg: 'argon2', mib: 64, passes: 9 }, slots: slots(true),
    place: { ok: true, state: 'ok', kind: 'kdbx', disk: '', removable: false, name: 'Contraseñas.kdbx', folder: '~/Contraseñas', ...place }, ...extra });
  const old = { exists: true, unlocked: true, count: 4, autolock: 300, places: true, format: 'lvault', slots: slots(false), place: { ok: true, state: 'none' } };
  const asked = (op) => V.reqs.filter((q) => q.op === op).pop();
  const say = async (main) => { V.main = main; V.vault.event({ ev: main.unlocked ? 'place' : 'locked', v: 'main' }); V.vault.event({ ev: 'place' }); await sleep(900); };
  (async () => {
    await sleep(2500);
    sdk.getApp('passwords').protected = false;
    sdk.wm.setProtected = () => {};
    V.main = { exists: false, unlocked: false, slots: [], places: true, format: 'lvault', place: { ok: true, state: 'none' } };
    const w = sdk.wm.open('passwords');
    await sleep(1200);
    sdk.wm.setFrame(w, { x: Math.round((lord.screen.width - 1080) / 2), y: 60, w: 1080, h: 700 });
    await wait('the first run says where it goes', () => has(F('createSub')) && has(`${F('name')}.kdbx`) && has(F('have')));
    await shot('first run');
    // an event gets to the window before the answer: the recovery key has to be shown all the same
    V.answers.create = () => { V.main = kdbx({ recoveryNew: true }); V.vault.event({ ev: 'place', v: 'main' }); return null; };
    for (const label of ['create.password', 'create.repeat']) await type(t(`passwords.${label}`), 'demo-demo-1');
    await press(t('passwords.create.button'));
    await sleep(700);
    V.vault.answer({ ok: true, recovery: 'ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH' });
    await wait('a new vault shows its recovery key', () => has(t('passwords.recovery.title')) && !has(F('recoveryNew')));
    await typeBack('ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH');
    await press(t('passwords.recovery.done'));
    await wait('and then the vault, with nothing pending', () => V.reqs.some((q) => q.op === 'recovery-seen') && !has(t('passwords.recovery.title')));
    delete V.answers.create;
    await say({ ...kdbx(), unlocked: false });
    await wait('locked: which file', () => has(t('passwords.unlock.title')) && [...ids(`Contraseñas.kdbx\n~/Contraseñas`)].length > 0);
    await shot('locked');
    await say({ ...kdbx({}, { state: 'no-disk', disk: 'PENDRIVE', removable: true, folder: 'PENDRIVE/claves' }), unlocked: false });
    await wait('its disk away: no new vault is offered', () => has(F('onDisk', { disk: 'PENDRIVE' })) && has(F('openCopy')) && !has(t('passwords.create.button')));
    await shot('no disk');
    await say(kdbx());
    const settings = async (tab) => { const s = ids('⚙').pop(); const b = box(s); for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, s, b[0] + b[2] / 2, b[1] + b[3] / 2, 0); await sleep(700); if (tab) { const k = ids(tab).sort((x, y) => box(y)[1] - box(x)[1])[0]; if (k) { const c = box(k); for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, k, c[0] + c[2] / 2, c[1] + c[3] / 2, 0); await sleep(500); } } };       // the lowest: the menu bar has a File too
    await settings(F('tab'));
    await wait('Settings → File', () => has(F('move')) && has(F('other')) && has(F('work')));
    await shot('Settings, File');
    await press(F('move'));
    await wait('moving to a stick says that it can be unplugged', () => has(F('removable')) && has(F('moveGone')));
    await press(F('moveButton'));
    step('it asks for that place, by its number', asked('place-move')?.to > 40 && asked('place-move').leave === false);
    await say({ ...kdbx(), unlocked: false });
    await say(kdbx({ waiting: 'no-disk', conflicts: 1 }, { state: 'no-disk', disk: 'PENDRIVE', folder: 'PENDRIVE/claves' }));
    await wait('changes that wait are said', () => has(F('waitDisk', { disk: 'PENDRIVE' })) && has(F('conflicts', { count: 1 })));
    await shot('waiting');
    V.answers['merge-list'] = { ok: true, conflicts: [{ id: V.items[2].id, kind: 'both', mine: true, which: '0123456789abcdef0123456789abcdef', past: { t: now - 86400, title: 'Tienda Demo', f: [{ k: 'username', t: 'text', v: 'ana.nueva@example.test' }, { k: 'password', t: 'hidden', has: true }] } }] };
    await press(F('look'));
    await wait('both versions', () => has(F('merge.both')) && has(F('here')) && has(F('there')));
    await shot('both sides');
    V.answers['merge-list'] = { ok: true, conflicts: [] };
    await press(F('there'));
    await press(F('keepThis'));
    step('the other one is chosen, and which', asked('merge-choose')?.other === true && asked('merge-choose').which === '0123456789abcdef0123456789abcdef');
    await say({ ...kdbx(), unlocked: false });
    await say(kdbx());
    // what couldn't be compared, a file of Mail's keys with no key, and a copy beside it
    await say({ ...kdbx(), unlocked: false });
    await say(kdbx({ unseen: true, mailkeysLost: true }, { beside: 'Contraseñas.kdbx.1.kdbx' }));
    await wait('each one is said', () => has(F('unseen')) && has(F('mailkeysLost')) && has(F('beside', { name: 'Contraseñas.kdbx.1.kdbx' })));
    await shot('told');
    await press(F('join'));
    await sleep(400);
    step('the later one is joined with one press', asked('place-join')?.later === true && !asked('place-join').to);
    await press(F('joinDots'));
    await sleep(400);
    step('a copy is joined only after choosing it', asked('place-join')?.to > 40);
    await wait('and it says so', () => has(F('joined')));
    // changes kept of a file that never said who it is, with this one's origin; and others of a vault that has nothing to do with it
    await say({ ...kdbx(), unlocked: false });
    const from = 'fedcba9876543210fedcba9876543210', when = sdk.formatDate(new Date((now - 86400) * 1000));
    await say(kdbx({ strays: [{ name: 'Viajes.kdbx', date: now - 86400 }, { name: 'Trabajo.kdbx', date: now - 86400, kin: from }] }));
    await wait('this vault or a copy of it: it is asked, apart from the others', () => has(F('kin', { name: 'Trabajo.kdbx', date: when })) && has(F('strays', { name: 'Viajes.kdbx', date: when })));
    await shot('this vault, or a copy');
    await press(F('join'));
    await sleep(400);
    step('yes: which, and nothing else is asked for', asked('place-join')?.kin === from && !asked('place-join').to && !asked('place-join').later);
    step('and what became of it is true of this one', has(F('kinJoined')) && !has(F('joined')));
    await say({ ...kdbx(), unlocked: false });
    await say(kdbx());
    await settings(t('passwords.set.tabUnlock'));
    step('the file’s own key can’t be removed', ids(t('passwords.set.remove')).length === 2);
    await press(t('passwords.set.remove'));
    await wait('first, who is there', () => has(F('proveHint')));
    const field = ids(t('passwords.unlock.password')).pop();
    if (field) { const b = box(field); for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, field, b[0] + 20, b[1] + b[3] / 2, 0); }
    await press(F('continue'), true);
    await wait('then, which keys stay', () => has(F('keepHint')) && has(F('oldCopiesKey')) && has(F('goes')));
    step('prepared for that key, after proving', asked('prepare')?.what === 'change' && asked('prepare').slot === 'aa' && V.reqs.some((q) => q.op === 'prepare' && q.what === 'prove'));
    V.answers['slot-add'] = { ok: true, slot: 'bb' };
    await press(F('touchOne'));
    await press(t('privacy.allow'));
    await wait('the one touched stays', () => has(F('stays')));
    await shot('a key off');
    await press(t('passwords.cancel'));
    step('giving it up is told', asked('prepare')?.what === '');
    // a new password in the same step: the key goes with it (docs/PASSWORDS-KDBX.md 4.3)
    const prove = async () => {
      const f = ids(t('passwords.unlock.password')).pop();
      if (f) { const b = box(f); for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, f, b[0] + 20, b[1] + b[3] / 2, 0); }
      await press(F('continue'), true);
    };
    await settings(t('passwords.set.tabUnlock'));
    await press(t('passwords.set.remove'));
    await wait('who is there, again', () => has(F('proveHint')));
    await prove();
    await press(F('changeToo'));
    await wait('and the password in the same step', () => !has(F('oldCopiesKey')) && has(F('oldCopies')) && has(t('passwords.create.password')));
    for (const label of ['create.password', 'create.repeat']) await type(t(`passwords.${label}`), 'demo-demo-2');
    V.answers['slot-add'] = { ok: true, recovery: 'ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH' };
    await press(t('passwords.set.remove'), true);
    await wait('one request: the password, with that key taken off', () => asked('slot-add')?.method === 'password' && asked('prepare')?.slot === 'aa' && !asked('slot-del') && has(t('passwords.recovery.title')));
    await typeBack('ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH');
    await press(t('passwords.recovery.done'));
    // the password changed in another program: nothing is renewed by itself
    await say({ ...kdbx(), unlocked: false });
    await say(kdbx({ waysStale: true, proved: true }));
    await wait('the bar says the keys don’t open it', () => has(F('waysStale')));
    await shot('changed outside');
    await press(F('renew'));
    await wait('straight to the keys: the password was just typed', () => has(F('renewTitle')) && has(F('keepHint')) && !has(F('proveHint')) && !has(F('changeToo')));
    await shot('renew');
    V.answers['recovery-new'] = { ok: true, recovery: 'ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH' };
    await press(t('passwords.save'));
    await wait('and a new recovery key', () => asked('recovery-new') && has(t('passwords.recovery.title')));
    await typeBack('ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH');
    await press(t('passwords.recovery.done'));
    // a new recovery key alone says what the old one still opens
    await say({ ...kdbx(), unlocked: false });
    await say(kdbx({ recoveryNew: true }));
    await press(t('safes.cfg.recovery.new'));
    await wait('why, first', () => has(t('safes.cfg.recovery.why')) && !has(F('proveHint')));
    await press(t('safes.cfg.recovery.lostIt'));
    await wait('who is there, for a recovery key', () => has(F('proveHint')));
    await prove();
    await wait('what the old recovery key still opens', () => has(F('oldRecovery')) && has(F('changeToo')));
    await shot('a new recovery key');
    await press(t('passwords.cancel'));
    V.offer = true;
    await say({ ...old, unlocked: false });
    await say(old);
    await wait('today’s vault: offered once', () => has(F('offer')));
    await shot('the offer');
    await press(F('convertDots'));
    await wait('where', () => has(F('convertAbout')) && has(`${F('name')}.kdbx`));
    await shot('convert, where');
    V.answers.prepare = (q) => (q.what === 'convert' ? { ok: true, items: 4, atts: 1, mailkeys: 0, bytes: 100, big: false } : { ok: true });
    await press(F('continue'));
    await wait('the keys, and the new recovery key, before converting', () => has(F('convertKeys')) && !has(F('goes')) && V.reqs.filter((q) => q.op === 'create').length === 1);
    V.answers['slot-add'] = { ok: true, slot: 'aa' };
    await press(F('touchOne'));
    await shot('convert, keys');
    V.answers.create = () => { V.main = kdbx({ slots: [{ id: 'dd', type: 'password', main: true }, { id: 'ee', type: 'fido', label: 'YubiKey azul', created: now }, { id: 'ff', type: 'recovery' }] }); return { ok: true, recovery: 'ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH', items: 4, atts: 1, fixed: 0 }; };
    await press(F('convertButton'));
    await wait('the new recovery key', () => has(t('passwords.recovery.title')));
    await typeBack('ABCDE-FGHJK-MNPQR-STVWX-YZ012-34567-89ABC-DEFGH');
    await press(t('passwords.recovery.done'));
    await wait('what became of it, and the key to add', () => has(F('convertedHint', { items: 4, atts: 1 })) && has(F('addThem', { names: 'YubiKey de repuesto' })) && !has(F('recoveryNew')));
    await shot('converted');
    V.offer = false;
    await say({ ...kdbx(), unlocked: false });
    await say(kdbx({}, { old: { kind: 'lvault', date: now, state: 'ok', own: true, made: true, name: 'contrasenas.lvault', folder: '~' } }));
    await settings(F('tab'));
    await press(F('goBack'));
    await wait('the vault from before', () => has(F('sure.back')) && has(F('backAsWas')) && has(F('backWith')));
    await shot('from before');
    step('it was made from it: it can be deleted', has(F('beforeHint')) && has(F('delete')));
    await press(t('passwords.cancel'));
    // without the mark of the conversion
    await say(kdbx({}, { old: { kind: 'lvault', date: now, state: 'ok', own: true, made: false, name: 'contrasenas.lvault', folder: '~' } }));
    await wait('nobody knows that it was made from it: it is said, and it can not be deleted', () => has(F('beforeUnsure')) && has(F('goBack')) && !has(F('delete')) && !has(F('beforeHint')));
    await press(F('goBack'));
    await wait('there is a way back, and nothing of this one is written in it', () => has(F('sure.backOther')) && has(F('backAsWas')) && !has(F('backWith')));
    await shot('from before, not known');
  })().catch((e) => log(`error missing (${e && e.message})`)).then(() => log('done'));
})();
