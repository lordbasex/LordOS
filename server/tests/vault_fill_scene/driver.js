// driver.js — goes after the theme bundle in tests/app_scene_headless.sh vault_fill_scene (docs/PASSWORDS-VAULTS.md 6, V6): the Terminal's
// bars and the natives behind the sign-ins, with real lord-vaults: three vaults in the list, the first one open and two locked. What two open ones
// answer is build/vfill-e2e's (only Passwords opens another vault). TMPDIR on a disk, not in memory.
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
  const got = () => { try { return lord.fs.read(`${lord.fs.home()}/got`).split('\n').filter(Boolean); } catch (e) { return []; } };
  const said = []; const real = globalThis.__lordTerm;
  globalThis.__lordTerm = (sid, type, data) => { if (['fill', 'saved', 'save', 'secret'].includes(type)) said.push([sid, type, data]); return real(sid, type, data); };
  const last = (type) => said.filter((x) => x[1] === type).pop();
  const ID = '0123456789abcdef0123456789abcdef';
  const chars = {}; const fieldSaid = globalThis.__lordSecret;
  globalThis.__lordSecret = (h, what, n) => { chars[h] = n; return fieldSaid ? fieldSaid(h, what, n) : undefined; };
  const words = {}, answered = globalThis.__lordSecretAsync;
  globalThis.__lordSecretAsync = (id, w, k) => { words[id] = w; return answered(id, w, k); };
  const word = async (r) => { if (typeof r !== 'number') return r; for (let i = 0; i < 100 && !words[r]; i++) await sleep(50); return words[r]; };
  (async () => {
    await sleep(2500);
    step('nothing is said while all are locked', (await sdk.openVaults())?.vaults.length === 0);
    await sdk.vaultRequest('unlock', { method: 'password', password: 'una clave larga' });
    const open = await sdk.openVaults();
    step('only the open one is named', open.vaults.length === 1 && open.vaults[0].no === 0 && open.entries.length === 2 && open.entries.every((e) => e.vault === 0) && !JSON.stringify(open).includes('Trabajo') && !JSON.stringify(open).includes('Casa'), JSON.stringify(open.vaults));
    const w = sdk.wm.open('terminal');
    sdk.wm.setFrame(w, { x: 140, y: 90, w: 900, h: 560 });
    await sleep(2500);
    const sid = lord.term.list()[0];
    lord.term.write(sid, 'bash ~/bin/go ana@10.0.0.20\r');
    await wait('the bar', () => has(t('terminal.secret.usePasswords')));
    await press(t('terminal.secret.usePasswords'));
    const first = open.vaults[0].name, at = open.vaults[0].open;
    await wait('its item, with its vault beside it, and no other\'s name', () => has('ssh principal') && has(first) && !has('Trabajo') && !has('Casa'));
    await shot(1, 'one open');
    // what isn't a vault's number is refused; one that is locked is said and falls back to none
    step('what is not a number of a vault is refused', [1.5, -1, NaN, 4294967296].every((v) => lord.term.fill(sid, v, ID, 'password', 0, at) === false) && lord.term.fill(sid, 'otra', ID, 'password', 0) === false);
    step('a locked one is asked nothing', lord.term.fill(sid, 1, ID, 'password', 0, 1) === true);
    await wait('and it is said', () => last('fill')?.[2] === 'locked');
    said.length = 0;
    step('nor the open one, from a list of another opening', at > 0 && lord.term.fill(sid, 0, ID, 'password', 0, at + 1) === true);
    await wait('and it is said too', () => last('fill')?.[2] === 'locked');
    step('nothing was typed', got().length === 0);
    await press('ssh principal');
    await wait('the password of the one pressed', () => got()[0] === 'de-la-principal', 100);
    // a password typed by the person: kept until it is saved in the one chosen
    lord.term.write(sid, '\x03');
    await sleep(600);
    lord.term.write(sid, 'bash ~/bin/go ana@10.0.0.21\r');
    await wait('another one asks', () => last('secret')?.[2] && got().length === 1 && has(t('terminal.secret.typeIt')));
    for (const c of ['a', 'b', 'c', '1', '2', '3']) { lord.term.key(sid, c, c, c, 0); await sleep(40); }
    lord.term.key(sid, 'Enter', '\r', 'Enter', 0);
    await wait('it is offered', () => has(t('terminal.save.save')), 60);
    await wait('where it goes, with only one open too', () => has(t('passwords.fill.saveIn')) && has(first) && !has('Trabajo') && !has('Casa'));
    const token = JSON.parse(last('save')[2]).token;
    step('not in what is not a vault', lord.term.saveSecret(sid, token, 1.5) === false && lord.term.saveSecret(sid, token, 'x') === false);
    lord.term.saveSecret(sid, token, 2, 1);
    await wait('nor in a locked one, and it is said', () => last('saved')?.[2] === `${token} 2 locked`);
    await sleep(300);
    await press(t('terminal.save.save'));
    await wait('saved in the open one', () => last('saved')?.[2] === `${token} 0 ok`, 400);
    const after = await sdk.openVaults();
    step('there it is', after.entries.length === 3 && after.save === 0 && after.entries.some((e) => e.title === 'ssh ana@10.0.0.21'));
    // into a field, and one kept
    const h = lord.secret.add();
    step('into a field', await word(lord.secret.fill(h, { entry: ID, vault: 0, open: at })) === 'ok' && chars[h] === 'de-la-principal'.length, `${chars[h]}`);
    step('as with one vault, at once', lord.secret.fill(h, { entry: ID }) === 'ok');
    step('of a locked one, or from a list of another opening', await word(lord.secret.fill(h, { entry: ID, vault: 1, open: 1 })) === 'locked' && await word(lord.secret.fill(h, { entry: ID, vault: 0, open: at + 1 })) === 'locked' && await word(lord.secret.fill(h, { entry: ID, vault: 0 })) === 'locked');
    step('of what is not one', await word(lord.secret.fill(h, { entry: ID, vault: 1.5 })) === 'bad' && await word(lord.secret.fill(h, { entry: ID, vault: '0' })) === 'bad');
    const k = lord.secret.keep(h, 'lan', false, 'nas.casa'), entry = JSON.stringify({ cat: 'network', title: 'nas', f: [{ k: 'password', t: 'hidden', v: '' }] });
    step('one kept isn\'t saved in a locked one', await word(lord.secret.keepSave(k, 'lan', 'nas.casa', entry, 1, 1)) === 'locked');
    step('it is in the open one', await word(lord.secret.keepSave(k, 'lan', 'nas.casa', entry, 0, at)) === 'ok' && (await sdk.openVaults()).entries.length === 4);
    step('nor for another target', await word(lord.secret.keepSave(k, 'lan', 'otro.casa', entry, 0, at)) === 'bad');
    const sent = lord.secret.keepSave(k, 'lan', 'nas.casa', JSON.stringify({ id: 'ab'.repeat(16), cat: 'network', title: 'nas dos', f: [{ k: 'password', t: 'hidden', v: '' }] }));
    step('as with one vault: it is answered later, and lord-server doesn\'t wait', typeof sent === 'number' && await word(sent) === 'ok');
    step('the same item again is the same item', await word(lord.secret.keepSave(k, 'lan', 'nas.casa', JSON.stringify({ id: 'ab'.repeat(16), cat: 'network', title: 'nas dos', f: [{ k: 'password', t: 'hidden', v: '' }] }))) === 'ok' && (await sdk.openVaults()).entries.filter((e) => e.title === 'nas dos').length === 1);
    lord.secret.keepDrop(k);
  })().catch((e) => log(`error missing (${e && e.message} ${e && e.stack})`)).then(() => log('done'));
})();
