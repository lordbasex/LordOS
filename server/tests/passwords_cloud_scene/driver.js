// driver.js — goes after the theme bundle in tests/app_scene_headless.sh passwords_cloud_scene: a vault in step with a file in one of the
// person's accounts (apps/passwords/Cloud.jsx, docs/PASSWORDS-VAULTS.md 8), over made-up vaults and accounts; no rclone and no lord-vault.
//   1 only on this computer   2 where it is kept          3 up to date                 4 waiting for the network
//   5 joining                 6 it needs the person        7 an earlier version          8 its password there is another
//   9 which one stays        10 a copy beside it          11 stopping                    12 a new one, in an account too
//  13 from an account        14 the bar over the list     15 narrow: settings, 16 narrow: where it is kept
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), rt = globalThis.__lordos.require('@lordos/runtime');
  const V = globalThis.__fakeVault, t = sdk.t, E = V.items;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ids = (s) => { const out = [], walk = (n, up) => { if (!n) return; if (n.text === s && up && box(up)) out.push(up); for (let c = n.first; c; c = c.next) walk(c, n.id); }; for (const r of rt.hostRoots()) walk(r.node, 0); return out; };
  const all = () => { const out = [], walk = (n) => { if (!n) return; if (n.text) out.push(n.text); for (let c = n.first; c; c = c.next) walk(c); }; for (const r of rt.hostRoots()) walk(r.node); return out; };
  const has = (s) => ids(s).length > 0;
  const W = (k, p) => t(`passwords.vaults.${k}`, p), P = (k, p) => t(`passwords.${k}`, p);
  const wait = async (what, ok) => { for (let i = 0; i < 40 && !ok(); i++) await sleep(200); step(what, ok()); };
  const click = (id, dx) => { const b = box(id), x = b[0] + (dx ?? b[2] / 2), y = b[1] + b[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, 0); };
  const press = async (s, last) => { for (let i = 0; i < 20 && !has(s); i++) await sleep(200); const a = ids(s), id = last ? a[a.length - 1] : a[0]; if (!id) { step(`something to press: ${s}`, false); return; } click(id); await sleep(500); };
  const key = async (code, name, mods = 0) => { globalThis.__lordKey(code, 1, name, '', name, mods); globalThis.__lordKey(code, 0, name, '', '', mods); await sleep(250); };
  const type = async (placeholder, text, end) => { for (let i = 0; i < 20 && !has(placeholder); i++) await sleep(200); const id = ids(placeholder).pop(); if (!id) { step(`a field to type in: ${placeholder}`, false); return; } click(id, 20); await sleep(200); if (end) await key(107, 'End'); for (const c of text) { globalThis.__lordKey(30, 1, c, c, c, 0); await sleep(12); globalThis.__lordKey(30, 0, c, '', '', 0); await sleep(12); } await sleep(300); };
  const shot = async (n, name) => {
    await sleep(800);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  const slotsOf = (type) => [{ id: '0000006d61696e00', type, main: true }];
  const asked = (op, no) => V.reqs.filter((q) => q.op === op && (no === undefined || q.vault === no)).pop();
  const called = (verb) => V.calls.filter((c) => c[0] === verb).pop();
  let w = 0;
  const frame = async (width) => { sdk.wm.setFrame(w, { x: Math.round((lord.screen.width - width) / 2), y: 50, w: width, h: 700 }); await sleep(500); };
  const again = async () => { if (w) { sdk.wm.close(w); await sleep(600); } w = sdk.wm.open('passwords'); await sleep(1200); await frame(1080); };
  // nothing written starts or ends beyond the window's edges (a text cut to its own width is inside them)
  const inWindow = (what) => {
    const f = sdk.wm.frame(sdk.windows.get().find((x) => x.id === w)), out = [];
    const walk = (n, up, inside) => { if (!n) return; const b = n.id ? box(n.id) : null, me = inside || !!(b && Math.abs(b[2] - f.w) < 3 && b[3] > f.h - 60 && b[3] <= f.h + 2); if (n.text && up && me) { const r = box(up); if (r && (r[0] < f.x - 1 || r[0] + r[2] > f.x + f.w + 1)) out.push(n.text); } for (let c = n.first; c; c = c.next) walk(c, n.id, me); };
    for (const r of rt.hostRoots()) walk(r.node, 0, false);
    step(what, !out.length, out.slice(0, 3).join(' | '));
  };
  const C = (k, p) => t(`passwords.cloud.${k}`, p);
  (async () => {
    await sleep(2500);
    sdk.getApp('passwords').protected = false;
    sdk.wm.setProtected = () => {};
    const now = Math.floor(Date.now() / 1000), sum = 'ab'.repeat(32);
    V.accounts = [{ id: 'a1', name: 'OneDrive', kind: 'onedrive', provider: 'OneDrive', address: 'ana.prueba@empresa.example', why: '' }, { id: 'a2', name: 'iCloud Drive', kind: 'iclouddrive', provider: 'iCloud Drive', address: 'ana@example.test', why: 'network' },
      { id: 'a3', name: 'Google Drive', kind: 'drive', provider: 'Google Drive', address: 'ana.demo@example.test', why: 'off' }];
    const work = V.add(0, 'Work', '#ff9f0a', 'briefcase', 'Work.kdbx', '~/Work/Keys', { open: true, items: [E(1, 'Customer panel', 'ana.test', 'internet', { fav: true }), E(2, 'Work mail', 'ana@company.example', 'email', { totp: true })] });
    V.add(1, 'Personal', '#0a84ff', 'person', 'Personal.kdbx', '~/Passwords', { used: now - 900 });
    const one = { name: 'OneDrive' }, was = { account: 'a1', object: 'Passwords/Work.kdbx', which: '', checked: now - 40, theirs: false, beside: [] };
    const is = (state, why, x) => { work.cloud = { ...was, state, why: why || '', ...x }; V.changed(); };
    const file = async () => { await press('Work'); await press(W('settings')); await press('Work', true); await press(W('itsSettings')); await press(P('file.tab')); };
    await again();
    await wait('open', () => has('Customer panel'));
    await file();
    await wait('nothing goes to an account unless the person says so', () => has(C('only')) && has(C('begin')) && !V.calls.some((c) => ['cloud-on', 'cloud-fetch'].includes(c[0])));
    await shot(1, 'only on this computer');
    await press(C('begin'));
    await wait('the accounts, with their address; "only here" is the one marked', () => has(C('where', { name: 'Work' })) && has(C('plus', one)) && has('ana.prueba@empresa.example') && has(C('off')) && !has(C('noteSafe', one)));
    await press(C('plus', { name: 'Google Drive' }));
    step('one that is off can’t be chosen', !has(C('fileIn', { name: 'Google Drive' })));
    await press(C('plus', one));
    await wait('its folder there, and what it means', () => has('Passwords/Work.kdbx') && has(C('noteSafe', one)) && has(C('strongNow')) && has(C('noKeyfile')));
    inWindow('it fits');
    await shot(2, 'where it is kept');
    await press(P('save'));
    await wait('that account and that file', () => { const c = called('cloud-on'); return c && c[1] === 0 && c[2] === 'a1' && c[3] === 'Passwords/Work.kdbx' && !has(C('noteSafe', one)); });
    is('ok');
    await file();
    await wait('up to date', () => has(C('in', one)) && has(C('ok')) && has(C('now')) && has('ana.prueba@empresa.example · Passwords/Work.kdbx'));
    await shot(3, 'up to date');
    await press(C('now'));
    step('Check Now looks', called('cloud-do')?.[2] === 'now');
    is('wait', 'network');
    await wait('with no network', () => has(C('waitNet')) && has(C('waitHint.network', one)));
    await shot(4, 'waiting for the network');
    is('join');
    await wait('joining', () => has(C('join')) && has(C('joinHint', one)) && !has(C('now')));
    await shot(5, 'joining');
    for (const [w, act] of [['gone', 'sendAgain'], ['other', 'change'], ['damaged', 'sendMine'], ['format', 'keepOlder'], ['again', 'sendMine'], ['big', 'change']]) {
      is('need', w, { which: sum });
      await wait(`needs: ${w}`, () => has(C('need')) && has(C(`needs.${w}`, one)) && has(C(act)));
      if (w === 'gone') await shot(6, 'it needs the person');
    }
    for (const w of ['off', 'signin', 'removed', 'locked', 'full']) { is('wait', w); await wait(`waits: ${w}`, () => has(C('wait')) && has(C(`waitHint.${w}`, one))); }
    is('wait', 'whatever'); await wait('waits: another reason', () => has(C('waitHint.other', one)));
    is('need', 'older', { which: sum });
    await wait('an earlier version: which one', () => has(C('needs.older', one)) && has(C('useThat')) && has(C('sendMine')));
    await shot(7, 'an earlier version');
    await press(C('useThat'));
    step('the answer is about the one they were told of', called('cloud-do')?.[2] === 'use' && called('cloud-do')[3] === sum);
    is('ok', '', { beside: ['Work (conflicted copy).kdbx'] });
    await wait('a copy beside it', () => has('Work (conflicted copy).kdbx') && has(C('beside')));
    await shot(10, 'a copy beside it');
    await press(P('file.join'), true);
    step('joined by its name', called('cloud-do')?.[2] === 'join' && called('cloud-do')[3] === 'Work (conflicted copy).kdbx');
    is('ok');
    await press(C('stop'));
    await wait('stopping: the one there stays', () => has(C('stopHint', one)) && has(C('stopIt')) && !called('cloud-off'));
    await shot(11, 'stopping');
    await press(P('cancel'));
    // its password there is another one
    is('need', 'key', { which: sum });
    await wait('its password there is another one', () => has(C('needs.key', one)) && has(C('keyDots')));
    let first = true;
    V.answers.unlock = (q) => (first ? { ok: true, choose: true, later: 'there' } : null);
    await press(C('keyDots'));
    await wait('it is asked, once', () => has(C('keyTitle')) && has(C('keyHint')));
    await type(P('unlock.password'), 'demo-demo-2');
    await shot(8, 'its password there');
    await press(P('file.continue'));
    await wait('and which one stays; the one changed last is proposed', () => asked('prepare', 0)?.what === 'cloud' && has(C('stayTitle')) && has(C('stayLater', { what: C('stay.there') })) && has(C('stay.here')) && !asked('cloud-stay'));
    await shot(9, 'which one stays');
    await press(C('stayGo'));
    await wait('joined', () => asked('cloud-stay', 0)?.stay === 'there' && !has(C('stayTitle')));
    first = false;
    delete V.answers.unlock;
    // the bar: only what needs the person
    is('wait', 'network');
    await sleep(600);
    step('nothing is said in the window of what solves itself', !all().some((x) => x === C('waitNet')) && !has(C('long', { date: sdk.formatDate(new Date((now - 40) * 1000)) })));
    is('need', 'older', { which: sum });
    await wait('what needs the person is', () => has(C('needs.older', { name: C('account') })) && has(P('file.look')));
    await shot(14, 'the bar');
    await press(P('file.look'));
    await wait('and it goes there', () => has(C('useThat')) && has(P('file.tab')));
    await frame(560);
    is('ok');
    await wait('narrow', () => has(C('ok')));
    inWindow('narrow: it fits');
    await shot(15, 'narrow: settings');
    await press(C('change'));
    await wait('narrow: where it is kept', () => has(C('where', { name: 'Work' })));
    inWindow('narrow: it fits, too');
    await shot(16, 'narrow: where it is kept');
    await press(P('cancel'));
    await frame(1080);
    // a new one, in an account too
    await press('Work');
    await press(P('menu.addVault'));
    await wait('adding: only on this computer at first', () => has(W('make')) && has(C('only')));
    await type(W('name'), 'Clients');
    const choose = ids(P('file.chooseFolder'));
    click(choose[choose.length - 1]); await sleep(500);
    await wait('where', () => has(C('where', { name: 'Clients' })));
    await press(C('plus', one));
    await wait('its own name', () => has('Passwords/Clients.kdbx'));
    await shot(12, 'a new one, in an account too');
    await press(P('file.continue'));
    for (const f of [W('itsPassword'), P('create.repeat')]) await type(f, 'demo-demo-1');
    V.answers.strength = { ok: true, score: 2, bits: 30 };
    await type(P('create.repeat'), '1', true);
    await press(W('make'));
    await wait('one that goes to an account needs a strong password', () => !called('new') || has(C('strongNew')));
    delete V.answers.strength;
    await press(P('cancel'));
    // one that another computer sends
    await press('Work');
    await press(P('menu.addVault'));
    await press(W('how.open'));
    await press(C('from'));
    await wait('from an account: which, and its name there', () => has(C('fromTitle')) && has('OneDrive') && !has(C('only')));
    await press('OneDrive');
    await shot(13, 'from an account');
    await press(C('bring'));
    await wait('it is being brought', () => called('cloud-fetch')?.[1] === 'a1' && has(C('bringing')));
    V.came({ error: 'gone' });
    await wait('it isn’t there: said', () => has(P('cloud.err.gone')) && has(C('bring')));
    await press(C('bring'));
    V.came({ token: 88, name: 'Passwords.kdbx', folder: '~/Passwords' });
    await wait('it came: as one that was chosen', () => has(W('addIt')) && has('Passwords.kdbx'));
    await type(W('filePassword'), 'demo-demo-1');
    await press(W('addIt'));
    await wait('added, and in step with that account', () => { const n = called('new') && V.vaults[V.vaults.length - 1].no, c = called('cloud-on'); return asked('prepare', n)?.to === 88 && c?.[1] === n && c[2] === 'a1' && c[3] === 'Passwords/Passwords.kdbx'; });
  })().catch((e) => log(`error missing (${e && e.message})`)).then(() => log('done'));
})();
