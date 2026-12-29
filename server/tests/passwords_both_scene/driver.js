// driver.js — goes after the theme bundle in tests/app_scene_headless.sh passwords_both_scene: a password and a security key together, the key's states, a new
// recovery key and a vault that asks for less than it did (docs/PASSWORDS-KDBX.md 4.4), over a made-up vault and a made-up key (pre.js). Each picture is a state:
//   1 a new vault that needs both, no key   2 a key with no PIN        3 giving it one          4 its PIN, ready         5 the touch asked again without it
//   6 the recovery key, and what the key is like    7 its settings     8 opening it, no key     9 opening it, its PIN   10 its PIN is locked
//  11 it asks for less than it did         12 it changed again         13 was it you?           14 it is being closed   15 it is still open
//  16 from now on both: what it means      17 the keys that stay       18 another key           19 it no longer needs both
//  20 why another recovery key             21 the new one              22 a key taken off       23 a key that isn't yours
//  24 open here, and somebody changed it   25 it asks for a lot        26 the recovery key, for one that asks for less         27 a recovery key never seen
//  28 the keys that aren't here go on working   29 a lost one is left out   30 it can't be the one that confirms   35 one that this computer can't check
//  37 more options               38 the same, its PIN locked              39 the same, with the one of last time
//  40 a forgotten password, with the recovery key: none of the keys was tried   41 one is asked for   42 it was touched   43 the password and a key for a file changed elsewhere
//  47 two keys of the same model, added the same day, and the one that is plugged in         48 the same, when the password changes
//  31, 32, 33, 34 narrow: opening it, less than it did, both from now on, a new vault; 36 the keys go on working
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
  const fill = async (placeholder, n) => { for (let i = 0; i < 20 && !has(placeholder); i++) await sleep(150); const id = ids(placeholder)[0]; if (!id) { step(`a field to type in: ${placeholder}`, false); return; } let ok = false; for (let i = 0; i < 20 && !ok; i++) { const f = ids(placeholder)[0]; if (f) { click(f, 20); await sleep(200); ok = S.type(n); } else await sleep(150); } step(`typed in ${placeholder}`, ok); await sleep(150); };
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
    step('with a password: other password programs open it with it', says(P('file.any')));
    await press(P('method.password'));
    await wait('needing both is one of the choices, and not the one chosen', () => has(P('method.both')));
    await press(P('method.fido'));
    await wait('with a security key alone: that isn’t said', () => !has(P('method.password')) && !says(P('file.any')));
    await press(P('method.fido'));
    await press(P('method.both'));
    step('nor with both', !says(P('file.any')));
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
    await wait('it asks for both', () => has(P('unlock.password')) && has(Z('sk.insert')) && has(Z('how.more')));
    await shot(8, 'opening it, with no key');
    // the other ways it has, in place of the fields
    await fill(P('unlock.password'), 4);
    await press(Z('how.more'));
    await wait('More Options: the two together, one way, and the recovery key; nothing it hasn’t', () => has(Z('how.ask')) && has(Z('how.name.both')) && has(P('method.recovery')) && !has(P('method.password')) && !has(P('method.fido')) && !has(P('method.keyfile')) && !has(P('unlock.button')));
    step('nothing is remembered yet: it isn’t called the one of last time', !has(Z('how.last')));
    await shot(37, 'more options');
    await key(1, 'Escape');
    await wait('Escape goes back to the fields, with what was typed', () => has('•'.repeat(4)) && has(Z('how.more')) && !has(Z('how.ask')));
    await press(Z('how.more'));
    await press(P('method.recovery'));
    await wait('picked: its field', () => has('XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX') && has(Z('how.recoveryHint')) && !has(P('unlock.password')));
    await press(Z('how.more'));
    await press(Z('how.name.both'));
    await wait('and back: what was typed for it isn’t there', () => has(P('unlock.password')) && has(Z('sk.insert')));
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

    await press(Z('how.more'));
    await wait('and in the list, with its reason; the recovery key is there', () => has(Z('how.locked')) && has(P('method.recovery')));
    await shot(38, 'more options, its PIN locked');
    // the word that this computer has of the last time
    const two = [{ id: '0000006d61696e00', type: 'password', created: 0, main: true }, { id: 'ab', type: 'fido', label: 'YubiKey', created: 0, pin: false }, { id: 'ac', type: 'recovery', created: 0 }];
    await again({ exists: true, both: false, main: { slots: two, last: 'fido' } });
    await wait('a key opened it the last time: it is what is asked for', () => has(Z('sk.insert')) && !has(P('unlock.password')));
    await press(Z('how.more'));
    await wait('and it says so', () => has(Z('how.last')) && has(P('method.password')) && has(P('method.recovery')) && !has(P('method.passkey')));
    await shot(39, 'more options, the one of last time');
    await press(P('method.password'));
    await fill(P('unlock.password'), 9);
    await press(P('unlock.button'));
    await wait('open with another', () => has('Demo Bank') && asked('unlock').method === 'password');
    for (const last of ['recovery', 'both', 'keyfile', 'x']) {
      await again({ exists: true, both: false, main: { slots: two, last } });
      await wait(`a word that isn’t of one of its ways (${last}): the one it was made with`, () => has(P('unlock.password')) && !has(Z('sk.insert')));
    }
    // a .kdbx may have been given a key file by another program: what isn’t known isn’t said until what it had doesn’t open it
    await again({ exists: true, both: false, main: { slots: two.slice(0, 1) } });
    await wait('one way only: no list', () => has(P('unlock.password')) && !has(Z('how.more')));
    V.errors = { unlock: 'bad-key' };
    await fill(P('unlock.password'), 9);
    await press(P('unlock.button'));
    await wait('it doesn’t open: with a key file is one of the ways', () => has(P('err.bad-key')) && has(Z('how.more')));
    await press(Z('how.more'));
    await wait('and it is there', () => has(P('method.passkey')) && has(P('method.keyfile')));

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

    // one that says nothing of its ways, opened with the recovery key: the way out is always there
    await again({ ...less, main: { less: 'another', lessMark: 'e'.repeat(64), slots: [{ id: '0000006d61696e00', type: 'password', created: 0, main: true }] } });
    await wait('another file is there: said first', () => has(Z('less.another', { name: 'Passwords' })) && !has(P('unlock.password')));
    await press(Z('open.anyway'));
    await press(Z('how.more'));
    await wait('the recovery key is one of the ways, though the file says nothing of it', () => has(P('method.recovery')));
    await press(P('method.recovery'));
    await fill('XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX', 47);
    await shot(26, 'the recovery key, for one that asks for less');
    await press(P('unlock.button'));
    await wait('open with it, with the yes for that file, and only to look at', () => asked('unlock').method === 'recovery' && asked('unlock').anyway === 'e'.repeat(64) && asked('unlock').secrets.recovery === 47 && has(Z('less.ask', { name: 'Passwords' })) && has(P('both.lookOnly')));
    await press(Z('less.me'));
    await wait('it was them: closed, to be opened again', () => asked('ways-mine') && !V.open && has(P('unlock.password')));
    await fill(P('unlock.password'), 9);
    await press(P('unlock.button'));
    await wait('and it opens as any other, with nothing asked', () => has('Demo Bank') && !('anyway' in asked('unlock')) && !has(Z('less.ask', { name: 'Passwords' })) && !has(P('both.lookOnly')));

    // a file that asks for a lot of memory: said before anything is typed. And a recovery key that was made and never shown, because the power went
    await again({ exists: true, main: { asks: 1024 } });
    await wait('it asks for a lot: how much, and that it may take a while', () => says(P('unlock.asks', { size: sdk.formatBytes(1024 * 1048576) })) && has(P('unlock.password')));
    await shot(25, 'it asks for a lot');
    await again({ exists: true, open: true, main: { recoveryNew: true } });
    await wait('nobody saw its recovery key: said, with a way to make another', () => has(P('file.recoveryNew')));
    await shot(27, 'a recovery key that was never seen');
    await press(Z('cfg.recovery.new'));
    await wait('another one, from there', () => has(Z('cfg.recovery.why')));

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
    const F = (n, p) => P(`file.others.${n}`, p);
    await wait('the keys go on working, and nothing is asked of them', () => has(F('title')) && has(F('why')) && ids(F('stays')).length === 2 && !has(P('file.touchOne')) && !has(F('touch')) && !has(P('file.goes')));
    await shot(28, 'the keys go on working');
    await press(F('out'));
    await wait('one that was lost: what it does, by its name', () => says(F('outWhy')) && says('Spare'));
    await shot(29, 'one is left out');
    V.errors['recovery-new'] = 'key-out';
    await press(P('save'));
    await wait('it can’t be the one that confirms: its name, and they are asked for another one', () => all().some((x) => x.includes('Spare') && x.includes(P('file.err.key-out'))) && has(P('file.continue')));
    await shot(30, 'the one left out can’t confirm');
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await wait('what they chose is still chosen', () => says(F('outWhy')) && says('Spare'));
    await press(P('save'));
    await wait('the new one, and the keys that open it now', () => asked('recovery-new')?.out === 'ab' && has(P('recovery.title')) && all().some((x) => x === F('now', { names: 'Demo key' })));
    await shot(21, 'the new recovery key');

    // a computer that can't check one of them
    V.gone = [];
    V.odd = ['ab'];
    const spare = V.slots.both[2], was = { ...spare };
    Object.assign(spare, { label: 'Demo key', created: spare.created - 40 * 86400 });      // two with one name: their days tell them apart
    await again(both);
    await settings();
    await press(P('set.change'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await wait('one that can’t be checked: it has to be touched', () => ids(F('stays')).length === 2 && says(F('touch')) && has(P('file.touchOne')));
    step('two keys with one name have their dates', V.slots.both.slice(1).every((s) => says(sdk.formatDate(new Date(s.created * 1000)))));
    await fill(P('create.password'), 12);
    await fill(P('create.repeat'), 12);
    await press(P('save'));
    step('it doesn’t go on without it', !asked('password-change'));
    await shot(35, 'one has to be touched');
    V.touches = 'ab';
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.touchOne'));
    await wait('touched', () => !says(F('touch')));
    await press(P('save'));
    await wait('both go on', () => { const q = asked('password-change'); return q && !q.out && has(P('recovery.title')); });
    V.odd = [];
    Object.assign(spare, was);

    // the password was forgotten: the recovery key puts another one, and none of the keys has been tried with it
    const forgotten = async (set) => {
      await again({ ...both, ...set });
      await settings();
      await press(P('set.change'));
      await press(Z('how.more'));
      await press(P('method.recovery'));
      await fill('XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX', 47);
      await press(P('file.continue'));
      await wait('the keys stay, and it says that none was tried', () => ids(F('stays')).length === 2 && has(P('both.notTried')) && has(P('both.try')) && has(P('both.oldCopies')) && !has(P('file.touchOne')) && !has(Z('cfg.pin.field')));
      await fill(P('create.password'), 12);
      await fill(P('create.repeat'), 12);
    };
    await forgotten({ key: null });
    await shot(40, 'none of the keys was tried');
    await press(P('save'));
    await wait('with none at hand it is saved, and the new recovery key is shown', () => asked('password-change')?.secrets.password === 12 && !asked('slot-add') && has(P('recovery.title')));
    await forgotten({});
    await press(P('both.try'));
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.touchOne'));
    await wait('one is touched: it will be tried, and nothing more is said', () => has(P('both.willTry')) && !has(P('both.notTried')) && !has(P('both.try')) && asked('slot-add') && !asked('slot-add').new && !asked('password-change'));
    await shot(42, 'one was touched');
    await press(P('save'));
    await wait('and it is saved', () => !!asked('password-change') && has(P('recovery.title')));
    await again(both);
    await settings();
    await press(P('set.change'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await wait('shown with a key: nothing about trying them', () => ids(F('stays')).length === 2 && !has(P('both.notTried')) && !has(P('both.try')));
    await fill(P('create.password'), 12);
    await fill(P('create.repeat'), 12);
    V.errors['password-change'] = 'need-key';
    await press(P('save'));
    await wait('one is asked for', () => has(P('file.err.need-key')) && has(Z('cfg.pin.field')) && has(P('file.touchOne')) && !has(P('both.notTried')));
    await shot(41, 'one is asked for');
    V.reqs.length = 0;
    await fill(P('create.password'), 12);
    await fill(P('create.repeat'), 12);
    await press(P('save'));
    step('it doesn’t go on without it', !asked('password-change'));
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.touchOne'));
    await wait('touched', () => has(P('both.willTry')));
    await press(P('save'));
    await wait('and it is done', () => !!asked('password-change') && has(P('recovery.title')));
    await again(both);
    await settings();
    await press(P('set.change'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await press(P('both.addNew'));
    await fill(Z('cfg.pin.field'), 6);
    await press(P('both.addThis'));
    await wait('a new key goes in with the change', () => has(P('both.added')) && asked('slot-add')?.new === true);

    // a key taken off
    await again(both);
    await settings();
    await press(P('set.remove'));
    await wait('shown with another one', () => has(P('both.delWith')) && has(P('file.takeOff')));
    await shot(22, 'a key taken off');

    // what can't confirm a change isn't what is asked for, nor is a PIN asked for it
    V.plug({ ...K, rows: ['ab'] });
    await wait('the one that is taken off is plugged in: another one, and no PIN', () => has(Z('sk.other')) && has(P('file.err.that-key')) && !has(Z('cfg.pin.field')));
    await shot(54, 'the key that is taken off, plugged in');
    V.plug({ ...K, rows: ['aa'] });
    await wait('the other one is', () => has(Z('cfg.pin.field')) && !has(Z('sk.other')));
    const old = V.slots;
    V.slots = { ...old, both: old.both.map((s) => (s.id === 'aa' ? { ...s, fresh: true } : s)) };
    await again(both);
    await settings();
    await press(P('set.remove'));
    await wait('the other one was added in this session: nothing is asked for, and how to do it is said', () => has(P('both.noneProves')) && !has(P('unlock.password')) && !has(Z('cfg.pin.field')));
    await shot(55, 'none that can confirm it');
    V.slots = { ...old, both: old.both.map((s) => (s.type === 'both' ? { ...s, fresh: true } : s)) };
    await again(both);
    await settings();
    await press(P('set.addFido'));
    await wait('nor to add one, when they are all new: what it needs is said, and nothing of taking one off', () => has(P('file.err.need-both')) && !has(P('both.noneProves')) && !has(P('unlock.password')));
    V.slots = { ...old, one: old.one.map((s) => (s.id === 'aa' ? { ...s, fresh: true } : s)) };
    await again({ exists: true, open: true, key: K, main: { last: 'fido' } });
    await settings();
    await press(P('set.change'));
    await wait('the last one used is a key added in this session: the password is what is asked for', () => has(P('file.proveHint')) && has(P('unlock.password')) && !has(Z('cfg.pin.field')) && !has(Z('sk.here')));
    await press(Z('how.more'));
    await wait('and it isn’t in the list', () => has(P('method.recovery')) && !has(P('method.fido')));
    V.slots = old;
    await again({ exists: true, open: true, key: K, main: { last: 'fido' } });
    await settings();
    await press(P('set.remove'));
    await wait('the last one used is the one that is taken off: the password first', () => has(P('file.proveHint')) && has(P('unlock.password')) && !has(Z('cfg.pin.field')));
    V.errors.unlock = 'not-key';
    await fill(P('unlock.password'), 9);
    await press(P('file.continue'));
    await wait('a key that answers with something else: said with its text', () => has(P('err.fido-no-credential')));

    // one that isn't theirs, and a file changed while it is open
    await again({ ...both, main: { unknownKeys: 1 } });
    await wait('a key that isn’t theirs: how it goes', () => has(P('both.unknown', { remove: P('file.others.out') })) && has(P('set.change')));
    await shot(23, 'a key that isn’t yours');
    await again({ ...both, main: { otherKey: true, otherBoth: true } });
    await press(P('file.typeIt'));
    await wait('it needs both: they are what is asked for', () => says(P('both.rekeyHint')) && has(P('unlock.password')) && has(Z('sk.here')));
    await shot(43, 'the password and a key for a file changed elsewhere');
    await press(Z('how.more'));
    await wait('and the recovery key is another way', () => has(P('method.recovery')) && has(P('method.password')));
    await press(P('method.password'));
    await fill(P('unlock.password'), 9);
    await press(P('file.open'));
    await wait('its password alone doesn’t open it', () => has(P('err.bad-key')) && asked('unlock').method === 'password' && has(P('file.open')));
    await press(Z('how.more'));
    await press(Z('how.name.both'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    V.errors.unlock = 'ways-ask'; V.main = { otherKey: true, otherBoth: true, lessMark: 'd'.repeat(64) };
    await press(P('file.open'));
    await wait('open here, and somebody changed how it opens: was it you?', () => has(Z('less.ask', { name: 'Passwords' })) && has(Z('less.me')) && has(Z('less.notMe')));
    await shot(24, 'changed while it is open');
    await press(Z('less.me'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.open'));
    await wait('the yes goes with that file, and it opens with both', () => asked('prepare')?.sure === 'd'.repeat(64) && asked('unlock').method === 'both' && !has(P('file.open')));
    await again({ ...both, main: { otherKey: true } });
    await press(P('file.typeIt'));
    await press(Z('how.more'));
    await wait('it needed both and doesn’t say so any more: its password first, and the others are there', () => has(P('file.sheetHint.rekey')) && has(P('method.password')) && has(Z('how.name.both')) && has(P('method.recovery')));
    await again({ exists: true, open: true, main: { otherKey: true } });
    await press(P('file.typeIt'));
    await press(Z('how.more'));
    await wait('one that never did: neither of those', () => has(P('method.password')) && !has(Z('how.name.both')) && !has(P('method.recovery')));

    // narrow
    await again({ exists: true, both: true, key: K }, 520);
    await wait('narrow: opening it', () => has(Z('sk.here')));
    await shot(31, 'narrow: opening it');
    // two keys of one model, added the same day
    const slots = V.slots.both, at = new Date(); at.setHours(9, 0, 0, 0);
    const day = Math.floor(at / 1000) - 12 * 86400, when = (s) => `${sdk.formatDate(new Date(s * 1000))} ${sdk.formatTime(new Date(s * 1000))}`;
    V.slots.both = [slots[0], { ...slots[1], label: K.name, created: day }, { ...slots[2], label: `${K.name} (2)`, created: day + 540 }, { ...slots[2], id: 'ac', label: K.name, created: day + 1080 }];
    const now = (l) => all().filter((s) => s.includes(P('key.now'))).length === l.length && l.every((x) => says(x));
    await again({ ...both, key: { ...K, rows: ['ab'] } });
    await settings();
    await wait('the same name and day: the time too', () => says(when(day)) && says(when(day + 1080)) && !says(when(day + 540)) && has(`${P('method.fido')} · ${K.name} (2)`));
    await wait('the one that is plugged in says so', () => now([`${sdk.formatDate(new Date(day * 1000))} · ${P('key.now')}`]));
    await shot(47, 'two keys of the same model');
    V.plug(null);
    await wait('taken out: none does', () => now([]));
    V.plug({ ...K, rows: ['ac'] });
    await wait('another one: its own row', () => now([`${when(day + 1080)} · ${P('key.now')}`]));
    V.plug({ ...K, mute: true });
    await wait('one that doesn’t say it: none', () => now([]));
    V.noUsb = true;
    V.plug({ ...K, rows: ['ab'] });
    await sleep(600);
    step('and none when Passwords may not use keys, with no question', now([]) && !has(t('privacy.allow')));
    V.noUsb = false;
    await again({ ...both, key: { ...K, rows: ['ac'] } });
    await settings();
    await press(P('set.change'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await wait('and in the change of the password', () => ids(P('file.others.stays')).length === 3 && says(when(day)) && now([when(day + 1080)]));
    await shot(48, 'the same, when the password changes');
    V.slots.both = slots;

    // Escape is Cancel, in the sheets that change how it opens
    const esc = () => (S.word('cancel') ? sleep(400) : key(1, 'Escape'));      // in a secret field lord-server has the key, and says so
    const open = (what) => { const was = V.reqs.length; return [() => has(P(what)), () => V.reqs.slice(was).some((q) => q.op === 'prepare' && q.what === '')]; };
    const change = 'set.adding.change';
    await again({ ...both, key: K });
    await settings();
    await press(P('set.change'));
    let [there, dropped] = open(change);
    await fill(P('unlock.password'), 9);
    await press(Z('how.more'));
    await key(1, 'Escape');
    await wait('in the list of other ways, Escape goes back to the form', () => there() && !dropped() && has('•'.repeat(9)) && has(Z('how.more')) && !has(Z('how.confirm')));
    click(ids('•'.repeat(9))[0], 20);
    await sleep(300);
    await esc();
    await wait('while a password is typed: closed, and what was prepared is dropped', () => !there() && dropped() && !asked('password-change'));
    await settings();
    await press(P('set.change'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await fill(P('create.password'), 12);
    [there, dropped] = open(change);
    await esc();
    await wait('with a new password typed: the same, and nothing was changed', () => !there() && dropped() && !asked('password-change'));
    await settings();
    await press(P('set.addFido'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await fill(Z('cfg.pin.field'), 6);
    V.slow = 2500;
    [there, dropped] = open('set.adding.fido');
    await press(P('save'));
    await wait('a key is asked for', () => has(P('fido.touchShort')) && !!asked('slot-add'));
    await key(1, 'Escape');
    await sleep(500);
    step('Cancel does nothing meanwhile, and neither does Escape', there() && !dropped() && has(P('fido.touchShort')));
    await wait('and it ends by itself', () => !there());
    // one of the keys that stay is being touched: Cancel is there, and the touch is for nothing
    V.odd = ['ab'];
    await again({ ...both, key: K });
    await settings();
    await press(P('set.change'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await fill(Z('cfg.pin.field'), 6);
    V.slow = 2500;
    V.touches = 'ab';
    [there, dropped] = open(change);
    await press(P('file.touchOne'));
    await wait('a key that stays is asked for', () => has(P('fido.touchShort')) && !!asked('slot-add'));
    await key(1, 'Escape');
    await wait('closed as with Cancel, and what was prepared is dropped', () => !there() && dropped());
    await sleep(3000);
    step('the touch that comes later changes nothing', !there() && !asked('password-change') && !has(P('recovery.title')) && V.reqs.filter((q) => q.op === 'slot-add').length === 1);
    V.odd = [];
    V.slow = 0;
    await again({ ...both, key: K });
    await settings();
    await press(P('set.change'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await fill(P('create.password'), 12);
    await fill(P('create.repeat'), 12);
    await press(P('save'));
    await wait('the new recovery key', () => has(P('recovery.title')));
    await key(1, 'Escape');
    await sleep(500);
    step('it isn’t closed with Escape: it is shown only once', has(P('recovery.title')));

    await again(less, 520);
    await wait('narrow: less than it did', () => has(L) && has(P('cancel')));
    await shot(32, 'narrow: less than it did');
    await again({ exists: true, open: true, key: K }, 520);
    await settings();
    await press(P('both.begin'));
    await wait('narrow: both from now on', () => has(P('both.beginTitle')));
    await shot(33, 'narrow: both from now on');
    await again({ ...both, key: K }, 520);
    await settings();
    await press(P('set.change'));
    await fill(P('unlock.password'), 9);
    await fill(Z('cfg.pin.field'), 6);
    await press(P('file.continue'));
    await wait('narrow: the keys go on working', () => ids(P('file.others.stays')).length === 2);
    await press(P('file.others.out'));
    await shot(36, 'narrow: the keys go on working');
    await again({ exists: false }, 520);
    await press(P('method.password'));
    await press(P('method.both'));
    await wait('narrow: a new vault', () => says(P('both.others')));
    await shot(34, 'narrow: a new vault');
    log('done');
  })().catch((e) => log(`error missing ${e && e.message} ${e && e.stack}`));
})();
