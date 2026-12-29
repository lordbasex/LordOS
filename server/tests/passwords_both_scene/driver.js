// driver.js — goes after the theme bundle in tests/app_scene_headless.sh passwords_both_scene: a password and a security key together, the key's states, a new
// recovery key and a vault that asks for less than it did (docs/PASSWORDS-KDBX.md 4.4), over a made-up vault and a made-up key (pre.js). Each picture is a state:
//   1 a new vault that needs both, no key   2 a key with no PIN        3 giving it one          4 its PIN, ready         5 the touch asked again without it
//   6 the recovery key, and what the key is like    7 its settings     8 opening it, no key     9 opening it, its PIN   10 its PIN is locked
//  11 it asks for less than it did         12 it changed again         13 was it you?           14 it is being closed   15 it is still open
//  16 from now on both: what it means      17 the keys that stay       18 another key           19 it no longer needs both
//  20 why another recovery key             21 the new one              22 a key taken off       23 a key that isn't yours
//  24 open here, and somebody changed it   31, 32, 33, 34 narrow: opening it, less than it did, both from now on, a new vault
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), rt = globalThis.__lordos.require('@lordos/runtime');
  const V = globalThis.__fakeVault, S = globalThis.__appScene, t = sdk.t;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ids = (s) => { const out = [], walk = (n, up) => { if (!n) return; if (n.text === s && up && box(up)) out.push(up); for (let c = n.first; c; c = c.next) walk(c, n.id); }; for (const r of rt.hostRoots()) walk(r.node, 0); return out; };
  const all = () => { const out = [], walk = (n) => { if (!n) return; if (n.text) out.push(n.text); for (let c = n.first; c; c = c.next) walk(c); }; for (const r of rt.hostRoots()) walk(r.node); return out; };
  const has = (s) => ids(s).length > 0, says = (s) => all().some((x) => x.includes(s));
  const P = (k, p) => t(`passwords.${k}`, p), Z = (k, p) => t(`safes.${k}`, p);
  const wait = async (what, ok) => { for (let i = 0; i < 40 && !ok(); i++) await sleep(150); step(what, !!ok()); };
  const click = (id, dx) => { const b = box(id), x = b[0] + (dx ?? b[2] / 2), y = b[1] + b[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, 0); };
  const press = async (s, first) => { for (let i = 0; i < 20 && !has(s); i++) await sleep(150); const a = ids(s), id = first ? a[0] : a[a.length - 1]; if (!id) { step(`something to press: ${s}`, false); return; } click(id); await sleep(400); };
  const key = async (code, name) => { globalThis.__lordKey(code, 1, name, '', name, 0); globalThis.__lordKey(code, 0, name, '', '', 0); await sleep(250); };
  const fill = async (placeholder, n) => { for (let i = 0; i < 20 && !has(placeholder); i++) await sleep(150); const id = ids(placeholder)[0]; if (!id) { step(`a field to type in: ${placeholder}`, false); return; } click(id, 20); await sleep(200); step(`typed in ${placeholder}`, S.type(n)); await sleep(150); };
  const shot = async (n, name) => {
    await sleep(700);
    let ok = false;
    try { const id = await sdk.media.screenshot('screenshots'); const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null; ok = !!(r && r.ok !== false); } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  const asked = (op) => V.reqs.filter((q) => q.op === op).pop();
  let w = 0;
  const frame = async (width) => { sdk.wm.setFrame(w, { x: Math.round((lord.screen.width - width) / 2), y: 40, w: width, h: 720 }); await sleep(500); };
  const again = async (set, width = 1040) => { if (w) { sdk.wm.close(w); await sleep(500); } V.reqs.length = 0; Object.assign(V, { open: false, both: false, main: {}, key: null, slow: 0, lockFails: '', lockSlow: 0, kept: 'yes', errors: {}, theirs: false, touches: '' }, set); w = sdk.wm.open('passwords'); await sleep(1000); await frame(width); };
  const settings = async () => { const items = (sdk.appMenus.get()[w] || []).flatMap((m) => m.items || []); items.find((x) => x?.label === P('menu.settings'))?.onClick(); await sleep(500); };
  // the group that is asked for, typed back
  const typeBack = async () => {
    const g = V.code.split('-'), n = g.findIndex((_, i) => has(Z('recovery.type', { n: i + 1 })));
    if (n < 0) { step('a group of the recovery key is asked for', false); return; }
    click(ids('XXXXX').pop(), 20);
    await sleep(200);
    for (const c of g[n]) { globalThis.__lordKey(30, 1, c, c, c, 0); await sleep(12); globalThis.__lordKey(30, 0, c, '', '', 0); await sleep(30); }
    await sleep(300);
  };
  const K = { name: 'YubiKey 5C NFC', pin: true };
  (async () => {
    await sleep(2500);
    sdk.getApp('passwords').protected = false;
    sdk.wm.setProtected = () => {};
    sdk.perms.set('passwords', 'usb', 'allow');

    // a new vault
    await again({ exists: false });
    await press(P('method.password'));
    await wait('needing both is one of the choices, and not the one chosen', () => has(P('method.both')));
    await press(P('method.both'));
    await wait('before it is made: what will open it elsewhere, and that a phone needs the recovery key', () => says(P('both.others')) && says(P('both.phone')));
    await wait('no key: plug it in', () => has(Z('sk.insert')));
    await shot(1, 'a new vault that needs both');
    V.plug({ ...K, pin: false });
    await wait('a key with no PIN: said, with what it means here', () => has(Z('sk.bare')) && has(Z('sk.bareBoth')) && !has(Z('sk.insert')));
    await shot(2, 'a key with no PIN');
    await press(P('create.button'));
    step('it doesn’t go on until they choose', !asked('create') && !asked('prepare'));
    await press(Z('sk.set'));
    await fill(Z('cfg.keyPin.new'), 6);
    await fill(Z('cfg.keyPin.again'), 6);
    await wait('giving it a PIN here', () => has(Z('cfg.keyPin.every')) && has(Z('sk.save')));
    await shot(3, 'giving it a PIN');
    await press(Z('sk.save'));
    await wait('it has it, by secret fields', () => has(Z('sk.given')) && asked('key-pin')?.secrets.newPin === 6 && asked('key-pin').secrets.repeat === 6);
    await fill(P('create.password'), 12);
    await fill(P('create.repeat'), 12);
    await fill(Z('cfg.pin.field'), 6);
    await wait('and whose PIN it is', () => has(P('key.pinWhy')));
    await shot(4, 'its PIN');
    V.slow = 2500; V.kept = 'no';
    await press(P('create.button'));
    await wait('touch it', () => has(P('fido.touch')));
    await wait('once more, without its PIN', () => has(Z('sk.again')));
    await shot(5, 'the touch asked again');
    await wait('made with both, the PIN and the password by secret fields', () => { const q = asked('create'); return q?.method === 'both' && q.secrets.pin === 6 && q.secrets.password === 12 && q.secrets.repeat === 12 && !q.anyway; });
    await wait('the recovery key, what it is for, and that this key answers without its PIN', () => has(P('recovery.title')) && has(P('both.recoveryBody')) && has(Z('sk.pinKept.no')));
    await shot(6, 'its recovery key');
    await press(P('recovery.done'));
    step('it isn’t closed before a group is typed back', has(P('recovery.title')));
    await typeBack();
    await press(P('recovery.done'));
    await wait('and then the vault', () => has('Demo Bank') && !has(P('recovery.title')));
    await settings();
    await wait('its settings: both, one row for each key, and what can’t be added isn’t offered', () => has(P('both.now')) && says('Spare') && has(P('both.end')) && has(P('set.change')) && !has(P('set.addKeyfile')) && !has(P('set.addPasskey')) && !has(P('both.begin')));
    await shot(7, 'its settings');

    // opening it
    await again({ exists: true, both: true });
    await wait('it asks for both', () => has(P('unlock.password')) && has(Z('sk.insert')) && has(P('method.both')));
    await shot(8, 'opening it, with no key');
    V.plug(K);
    await wait('the key is there: its PIN', () => has(Z('sk.here')) && has(K.name));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await shot(9, 'opening it');
    V.slow = 1200;
    await press(P('unlock.button'));
    await wait('touch it', () => has(P('fido.touch')));
    await wait('open, with both and nothing said about the file', () => has('Demo Bank') && asked('unlock').method === 'both' && !('anyway' in asked('unlock')) && asked('unlock').secrets.pin === 6);
    await again({ exists: true, both: true, key: { ...K, tries: 0 } });
    await wait('its PIN is locked: said before typing it', () => has(P('err.fido-pin-blocked')) && !has(Z('cfg.pin.field')));
    await shot(10, 'its PIN is locked');

    // it asks for less than it did
    const less = { exists: true, both: false, key: K, main: { less: 'both', lessMark: 'a'.repeat(64) } };
    await again(less);
    const L = Z('less.both', { name: 'Passwords' });
    await wait('it asks for less than it did: before anything can be typed', () => has(L) && says(Z('less.not')) && says(P('both.openCopy')) && has(P('file.openCopy')) && !has(P('unlock.password')) && !has(P('unlock.button')));
    await shot(11, 'it asks for less than it did');
    await press(Z('open.anyway'));
    await fill(P('unlock.password'), 9);
    V.main = { less: 'another', lessMark: 'b'.repeat(64) };                    // it changes between the notice and the opening
    await press(P('unlock.button'));
    await wait('another file came in its place: not opened, and asked again', () => !V.open && has(Z('less.again')) && has(Z('less.another', { name: 'Passwords' })) && asked('unlock').anyway === 'a'.repeat(64) && !has(P('unlock.password')));
    await shot(12, 'it changed again');
    await press(Z('open.anyway'));
    await fill(P('unlock.password'), 9);
    await press(P('unlock.button'));
    await wait('the yes is for that one; and it is open only to look at', () => asked('unlock').anyway === 'b'.repeat(64) && has(Z('less.ask', { name: 'Passwords' })) && has(P('both.lookOnly')));
    await shot(13, 'was it you?');
    V.theirs = true; V.lockSlow = 5000;
    await press(Z('less.notMe'));
    await wait('it isn’t closed yet, and it says so', () => has(Z('state.closing')) && has(Z('less.ask', { name: 'Passwords' })));
    await key(1, 'Escape');
    step('Escape doesn’t hide it', has(Z('less.ask', { name: 'Passwords' })));
    await shot(14, 'it is being closed');
    await wait('closed, and then the sheet goes', () => !V.open && !has(Z('less.ask', { name: 'Passwords' })));
    step('it wasn’t made known', !V.reqs.some((q) => q.op === 'ways-mine' && q.mine !== false));
    await again({ ...less, main: { less: 'added', lessMark: 'c'.repeat(64) } });
    await key(28, 'Enter');
    await wait('Enter is Cancel: the window goes and nothing was asked', () => !sdk.windows.get().some((x) => x.id === w) && !asked('unlock'));
    w = 0;
    await again(less);
    await press(Z('open.anyway'));
    await fill(P('unlock.password'), 9);
    await press(P('unlock.button'));
    await wait('open again', () => has(Z('less.ask', { name: 'Passwords' })));
    V.theirs = true; V.lockFails = 'busy';
    await press(Z('less.notMe'));
    await wait('it can’t be closed: it says that it is still open, and why', () => V.open && says(Z('less.stillOpen', { name: 'Passwords' })) && says(P('err.busy')) && has(Z('less.notMe')));
    await shot(15, 'it is still open');
    V.lockFails = '';
    await press(Z('less.me'));
    await wait('it was them: known, and unlocked once more', () => asked('ways-mine') && asked('ways-mine').mine !== false && !V.open && !has(Z('less.ask', { name: 'Passwords' })));

    // from now on both
    await again({ exists: true, open: true, key: K });
    await settings();
    await press(P('both.begin'));
    await wait('what it means comes first', () => has(P('both.beginTitle')) && says(P('both.others')) && says(P('both.phone')) && has(P('file.proveHint')) && has(P('unlock.password')));
    await shot(16, 'from now on both');
    await fill(P('unlock.password'), 9);
    await press(P('file.continue'));
    await wait('the keys that stay', () => asked('prepare')?.both === true && has(P('both.keep')) && has(P('file.goes')) && has(P('both.password')));
    await fill(P('create.password'), 12);
    await fill(P('create.repeat'), 12);
    await press(P('save'));
    step('with no key it doesn’t go on', !asked('password-change'));
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.touchOne'));
    await wait('one stays', () => has(P('file.stays')) && !asked('slot-add').new);
    await shot(17, 'a key that stays');
    await press(P('save'));
    await wait('changed, with another password; and a new recovery key', () => { const q = asked('password-change'); return q && q.secrets.password === 12 && q.secrets.repeat === 12 && has(P('both.recoveryBody')); });
    await again({ exists: true, open: true, key: K });
    await settings();
    await press(P('both.begin'));
    await fill(P('unlock.password'), 9);
    await press(P('file.continue'));
    await press(P('both.addNew'));
    await fill(Z('cfg.pin.field'), 6);
    V.slow = 300;
    await press(P('both.addThis'));
    await wait('another key, made for this', () => has(P('both.added')) && asked('slot-add')?.new === true);
    await shot(18, 'another key');

    // and no longer
    const both = { exists: true, open: true, both: true, key: K };
    await again(both);
    await settings();
    await press(P('both.end'));
    await wait('what it means', () => has(P('both.endTitle')) && has(P('both.endHint')) && has(P('unlock.password')) && has(Z('sk.here')));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await wait('the password that opens it alone', () => asked('prepare')?.both === false && has(P('both.endPassword')));
    await fill(P('create.password'), 12);
    await fill(P('create.repeat'), 12);
    await shot(19, 'it no longer needs both');
    await press(P('save'));
    await wait('the change was made, and a new recovery key', () => !!asked('password-change') && has(P('recovery.title')));

    // a new recovery key
    await again(both);
    await settings();
    await press(Z('cfg.recovery.new'));
    await wait('why, and when the one there is was made', () => has(Z('cfg.recovery.why')) && has(Z('cfg.recovery.made')) && has(P('key.new.seenBoth')) && !asked('prepare'));
    await shot(20, 'why another recovery key');
    await press(Z('cfg.recovery.lostIt'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    V.touches = 'aa';
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.touchOne'));
    await wait('one key stays; the other would go, and it is said', () => has(P('file.stays')) && has(P('file.goes')) && has(Z('sk.other')));
    V.plug(null); await sleep(300); V.plug({ ...K, name: 'Security Key NFC' });
    V.touches = 'ab';
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.touchOne'));
    await wait('both stay', () => !has(P('file.goes')));
    await press(P('save'));
    await wait('the new one', () => !!asked('recovery-new') && has(P('recovery.title')));
    await shot(21, 'the new recovery key');

    // a key taken off
    await again(both);
    await settings();
    await press(P('set.remove'));
    await wait('shown with another one', () => has(P('both.delWith')) && has(P('file.takeOff')));
    await shot(22, 'a key taken off');

    // one that isn't theirs, and a file changed while it is open
    await again({ ...both, main: { unknownKeys: 1 } });
    await wait('a key that isn’t theirs: how it goes', () => has(P('both.unknown')) && has(P('set.change')));
    await shot(23, 'a key that isn’t yours');
    await again({ ...both, main: { otherKey: true } });
    await press(P('file.typeIt'));
    await fill(P('unlock.password'), 9);
    V.errors.unlock = 'ways-ask'; V.main = { otherKey: true, lessMark: 'd'.repeat(64) };
    await press(P('file.open'));
    await wait('open here, and somebody changed how it opens: was it you?', () => has(Z('less.ask', { name: 'Passwords' })) && has(Z('less.me')) && has(Z('less.notMe')));
    await shot(24, 'changed while it is open');
    await press(Z('less.me'));
    await fill(P('unlock.password'), 9);
    await press(P('file.open'));
    await wait('the yes goes with that file', () => asked('prepare')?.sure === 'd'.repeat(64));

    // a file that asks for a lot of memory: said before anything is typed, while it waits for another vault, and when it doesn't go in
    await again({ exists: true, main: { asks: { mib: 1024, s: 12 } } });
    await wait('it asks for a lot: how much, and how long', () => says('GB') && says('12 s'));
    await shot(25, 'it asks for a lot');
    await fill(P('unlock.password'), 9);
    V.errors.unlock = { error: 'kdf-free', asks: 1024, free: 412, slow: 2500 };
    await press(P('unlock.button'));
    V.tell({ ev: 'kdf', wait: true });
    await wait('it waits for another vault, and says so', () => has(P('unlock.wait')));
    await shot(26, 'it waits for another vault');
    V.tell({ ev: 'kdf' });
    await wait('no memory for it: how much it asks for and how much there is', () => says('412 MB') && !has(P('unlock.wait')) && !says('12 s'));
    await shot(27, 'no memory for it');
    await again({ exists: true, open: true, main: { noRoom: true } });
    await wait('changed by another program, and no memory to read it', () => has(P('file.noRoom')));
    await shot(28, 'no memory to read what another program changed');

    // narrow
    await again({ exists: true, both: true, key: K }, 520);
    await wait('narrow: opening it', () => has(Z('sk.here')));
    await shot(31, 'narrow: opening it');
    await again(less, 520);
    await wait('narrow: less than it did', () => has(L) && has(P('cancel')));
    await shot(32, 'narrow: less than it did');
    await again({ exists: true, open: true, key: K }, 520);
    await settings();
    await press(P('both.begin'));
    await wait('narrow: both from now on', () => has(P('both.beginTitle')));
    await shot(33, 'narrow: both from now on');
    await again({ exists: false }, 520);
    await press(P('method.password'));
    await press(P('method.both'));
    await wait('narrow: a new vault', () => says(P('both.others')));
    await shot(34, 'narrow: a new vault');
    log('done');
  })().catch((e) => log(`error missing ${e && e.message} ${e && e.stack}`));
})();
