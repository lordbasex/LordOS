// driver.js — goes after the theme bundle in tests/app_scene_headless.sh backup_keys_scene: how encrypted backups open (docs/BACKUP-KEYS.md), over a made-up
// lord.backup and a made-up security key (standin.js). Each flow is made from the window, and what was asked of lord-server is looked at. Run it with
// SCENE_SIZE=1300x860 in en, es, de and ar, dark and light, with SCENE_WIN=1120x720 and 700x640. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene, b = P.b, t = sdk.t, x = (k, v) => t(`backup.keys.${k}`, v);
  const log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra && !ok ? ` (${extra})` : ''}`);
  const [W, H] = JSON.parse(String(lord.fs.read(`${lord.fs.home()}/scene.json`, 'text'))).win.split('x').map(Number);
  const bare = (s) => String(s).replace(/[\u2068\u2069\u200f]/g, '');
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const all = (label) => [...P.texts].filter(([, s]) => bare(s) === bare(label)).map(([raw]) => P.parent.get(raw)).filter((id) => id && box(id)).sort((a, c) => a - c);
  const shown = (label) => all(label).length > 0;
  const press = async (id, ms = 350) => { const r = box(id), p = [r[0] + r[2] / 2, r[1] + r[3] / 2]; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, ...p, 0); await sleep(ms); };
  // the one made last is the one over the others
  const click = async (label, at = -1, ms) => { const l = all(label), id = at < 0 ? l[l.length + at] : l[at]; if (!id) { log(`"${label}" missing`); return false; } await press(id, ms); return true; };
  // the button of a row of the sheet: the row is the one nearest to the heading `under`
  const beside = async (by, label, under) => {
    const at = (id) => { const r = box(id); return [r[0], r[1] + r[3] / 2]; }, near = (l, [X, Y]) => l.sort((p, q) => Math.hypot(at(p)[0] - X, (at(p)[1] - Y) * 4) - Math.hypot(at(q)[0] - X, (at(q)[1] - Y) * 4))[0];
    const head = all(under).pop(), row = head && near(all(by), at(head)), b_ = row && near(all(label), at(row));
    if (b_) await press(b_); else log(`"${label}" of "${by}" missing`);
  };
  const type = async (label, n) => { if (await click(label, -1, 200)) { P.type(n); await sleep(150); } };
  let n = 0;
  const shot = async (what) => {
    await sleep(300);
    const id = await sdk.media.screenshot('screenshots'), r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${++n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${what} ${r && r.ok !== false ? 'saved' : 'missing'}`);
  };
  const last = () => b.asked[b.asked.length - 1];
  const typeBack = async () => {                              // the group of the recovery key that is asked for
    const groups = b.RECOVERY.split('-'), n_ = groups.findIndex((g, i) => shown(t('safes.recovery.type', { n: i + 1 })));
    if (n_ < 0) { log('the group to type back missing'); return; }
    await click('XXXXX', -1, 200);
    for (const c of groups[n_]) { globalThis.__lordKey(30, 1, c, c, c.toLowerCase(), 0); globalThis.__lordKey(30, 0, c, '', c.toLowerCase(), 0); await sleep(25); }
    await sleep(200);
  };
  const tab = (k) => click(t(`backup.tab${k}`), 0), pass = t('backup.pass.ask'), fresh = t('backup.pass.new'), again = t('backup.pass.again'), pin = t('safes.cfg.pin.field');
  const flows = {
    // a disk that had the encryption of before: what it costs, how they will open, and the first set
    async first() {
      b.key(null); b.load('one'); b.set('3f0a91c2', { encrypted: true, locked: false }); await sleep(400);
      await click(t('backup.change'), -1); await click(x('card.better')); await sleep(700);
      await shot('what the new encryption costs');
      await click(x('move.next')); await shot('how they open: a password');
      await click(x('mode.both')); await shot('both together: no key yet');
      b.key({ pin: false }); await sleep(300); await shot('both together: a key without a PIN');
      b.key({ pin: true }); await sleep(300); await type(fresh, 16); await type(again, 16); await type(pin, 6); await shot('both together: everything is there');
      await click(x('ok.make'));
      step('asked to make it with both', last()?.q.what === 'make' && last().q.mode === 'both' && last().fields.join() === 'password,pin,repeat', JSON.stringify(last()));
      b.op({ st: 'insert' }); await shot('it waits for the key');
      b.op({ st: 'touch', left: 1 }); await shot('a touch, and one more after it');
      b.op({ st: 'work' }); await shot('one moment');
      b.op({ st: 'recovery', recovery: b.RECOVERY }); await shot('the recovery key');
      const before = b.asked.length;
      await click(x('rec.done')); step('it cannot be skipped', shown(x('rec.title')) && b.api.keysOp().st === 'recovery');
      await typeBack(); await shot('the recovery key, typed back');
      await click(x('rec.done')); await sleep(300);
      const d = b.cfg.jobs[0].dests;
      step('a second destination in the same place, and the one before by hand', b.asked.length === before && d.length === 2 && d[0].keys === b.ID && d[0].encrypt && d[1].interval === 'manual' && !d[1].keys && d[0].path === d[1].path, JSON.stringify(d));
      b.answer(); b.set(d[0].id, { encrypted: true, keys: b.ID }); await sleep(300); await shot('the job with both');
    },
    async open() {
      b.key({ pin: true }); b.keyed('both'); await sleep(400); await shot('a destination that is encrypted');
      await tab('Restore'); await shot('restore: closed');
      await click(x('do.openIt')); await shot('to open them: the password and the key');
      await type(pass, 12); await type(pin, 6); await click(x('ok.open'), -1);
      step('asked to open it', last()?.q.what === 'open' && last().q.proof === 'both' && last().fields.join() === 'proofPassword,proofPin', JSON.stringify(last()));
      b.op({ st: 'error', code: 'wrong' }); await shot('that is not it');
      await click(x('useRecovery')); await type(x('recovery'), 47); await shot('with the recovery key');
      await click(x('ok.open'), -1); step('with the recovery key alone', last()?.q.proof === 'recovery' && last().fields.join() === 'proofRecovery', JSON.stringify(last()));
      b.patch({ keySets: b.st.keySets.map((s) => ({ ...s, open: 594 })) }); b.op({ st: 'done', set: b.ID }); await sleep(300); await shot('restore: open');
      await tab('Jobs');
    },
    async ways() {
      b.key({ pin: true }); b.keyed('both', { open: 420 }); await sleep(400);
      await click(x('change')); await shot('how they open: one key');
      await click(t('backup.protect.done'));
      b.keyed('two', { computers: [{ name: 'pc-ana', added: b.st.keySets[0].made, this: true }, { name: 'notebook-ana', added: b.st.keySets[0].made, this: false }] }); await sleep(300);
      await click(x('change')); await shot('how they open: two keys and two computers');
      await click(x('addKey')); await shot('one more key'); await click(t('backup.cancel'));
      await click(x('remove')); await shot('a key less'); await click(t('backup.cancel'));
      await click(x('replace')); await click(t('safes.cfg.recovery.seen')); await type(pass, 12); await type(pin, 6); await shot('another recovery key');
      await click(x('ok.recovery'), -1); b.op({ st: 'recovery', recovery: b.RECOVERY }); await shot('another recovery key: what it does not undo'); await click(t('backup.cancel'));
      step('given up: nothing changed', b.api.keysOp().code === 'cancelled');
      await beside(x('mode.both'), t('backup.change'), x('opensWith')); await click(x('mode.password')); await type(pass, 12); await shot('from both to a password'); await click(t('backup.cancel')); await click(t('backup.protect.done'));
    },
    async later() {
      b.key({ pin: true }); b.keyed('password', {}, { later: { mode: 'both', ways: [{ kind: 'both', pin: true }, { kind: 'recovery' }] } }); await sleep(400); await shot('a later set that this computer does not know');
      await click(x('do.openIt'), 0); await shot('to open that one'); await click(t('backup.cancel'));
      b.key({ pin: true, tries: 0 }); b.keyed('bare'); await sleep(300); await tab('Restore'); await click(x('do.openIt')); await shot('a key whose PIN is locked, and that opens with a touch');
      await click(x('ok.open'), -1); step('a locked PIN stops nobody who opens with a touch', last()?.q.proof === 'key' && last().fields.length === 0 && b.api.keysOp().st === 'work', JSON.stringify(last()));
      await click(t('backup.cancel')); await tab('Jobs');
    },
    async dest() {
      b.key(null); b.load('one'); b.patch({ keySets: [] }); await sleep(400);
      await click(t('backup.dests.add')); await click('Travel'); await click(t('backup.sheet.crypt')); await shot('a new destination, encrypted: the first');
      await click(x('ok.make'), -1); await click(x('mode.key')); await shot('a security key alone'); await click(t('backup.cancel')); await click(t('backup.cancel'));
      b.keyed('both'); await sleep(300); await click(t('backup.dests.add')); await click('Travel'); await click(t('backup.sheet.crypt')); await shot('a new destination, encrypted: as the others');
      await click(t('backup.sheet.add')); const d = b.cfg.jobs[0].dests; step('it opens as the others', d.length === 2 && d[1].keys === b.ID && d[1].encrypt, JSON.stringify(d));
    },
  };
  (async () => {
    await sleep(2500);
    b.plug(sdk); b.load('one'); sdk.wm.open('backup');
    await sleep(1500);
    const w = (sdk.windows.get() || []).filter((v) => v.app === 'backup' || String(v.id).startsWith('backup')).pop();
    if (w) { sdk.wm.resize(w.id, W, H); sdk.wm.center(w.id); sdk.wm.focus(w.id); }
    await sleep(800);
    for (const [k, fn] of Object.entries(flows)) try { await fn(); } catch (e) { log(`${k} ended: ${e.message} missing`); }
    log('done');
  })();
})();
