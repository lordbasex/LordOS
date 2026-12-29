// driver.js — goes after the theme bundle in tests/app_scene_headless.sh backup_keys_scene: how encrypted backups open (docs/BACKUP-KEYS.md), over a made-up
// lord.backup and a made-up security key (standin.js). Each flow is made from the window, and what was asked of lord-server is looked at. Run it with
// SCENE_SIZE=1300x860 in en, es, de and ar, dark and light, with SCENE_WIN=1120x720 and 700x640. Everything at once is more screenshots than one session keeps: SCENE_ONLY=later,dest,exfat,apart,terminal goes apart. Lines start with "APP-SCENE" in the shell log.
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
  const until = async (label) => { for (let i = 0; i < 20 && !all(label).length; i++) await sleep(150); };      // a computer that is busy
  const click = async (label, at = -1, ms) => { await until(label); const l = all(label), id = at < 0 ? l[l.length + at] : l[at]; if (!id) { log(`"${label}" missing`); return false; } await press(id, ms); return true; };
  // the button of a row of the sheet: the row is the one nearest to the heading `under`
  const beside = async (by, label, under) => {
    await until(label); await until(under);
    const at = (id) => { const r = box(id); return [r[0], r[1] + r[3] / 2]; }, near = (l, [X, Y]) => l.sort((p, q) => Math.hypot(at(p)[0] - X, (at(p)[1] - Y) * 4) - Math.hypot(at(q)[0] - X, (at(q)[1] - Y) * 4))[0];
    const head = all(under).pop(), row = head && near(all(by), at(head)), b_ = row && near(all(label), at(row));
    if (b_) await press(b_); else log(`"${label}" of "${by}" missing`);
  };
  // a button of the sheet's own row: the one nearest to its Cancel, whatever else in the screen says the same (a notice, a card behind)
  const foot = async (label) => {
    await until(label);
    const mid = (id) => { const r = box(id); return r[1] + r[3] / 2; }, c = all(t('backup.cancel')).pop(), row = c ? all(label).filter((id) => Math.abs(mid(id) - mid(c)) < 6 && (sdk.direction() === 'rtl' ? box(id)[0] < box(c)[0] : box(id)[0] > box(c)[0])) : [];
    if (row.length) await press(row.pop()); else log(`"${label}" beside Cancel missing (${JSON.stringify([c && box(c), all(label).map(box)])})`);
  };
  // (a field of the sheet: what is under it can say the same, and its texts may have been made later)
  const type = async (label, n) => {
    await until(label);
    const c = all(t('backup.cancel')).pop(), up = c ? all(label).filter((id) => box(id)[1] < box(c)[1]) : [];
    if (up.length ? (await press(up.pop(), 200), true) : await click(label, -1, 200)) { P.type(n); await sleep(150); }
  };
  let n = 0;
  const shot = async (what) => {
    await sleep(300);
    const id = await sdk.media.screenshot('screenshots'), r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${++n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${what} ${r && r.ok !== false ? 'saved' : 'missing'}`);
  };
  const down = async (label, by = -30) => { const id = all(label).pop(); if (id) globalThis.__lordEvent('wheel', id, 2, 2, by); await sleep(300); };
  const last = () => b.asked.filter((a) => a.q).pop();
  const typeBack = async () => {                              // the group of the recovery key that is asked for
    const groups = b.RECOVERY.split('-'), n_ = groups.findIndex((g, i) => shown(t('safes.recovery.type', { n: i + 1 })));
    if (n_ < 0) { log('the group to type back missing'); return; }
    await click('XXXXX', -1, 200);
    for (const c of groups[n_]) { globalThis.__lordKey(30, 1, c, c, c.toLowerCase(), 0); globalThis.__lordKey(30, 0, c, '', c.toLowerCase(), 0); await sleep(25); }
    await sleep(200);
  };
  // every group of the key, its number and the field to type one are inside the sheet, over its buttons, and none is drawn over another
  const whole = (what) => {
    const w = (sdk.windows.get() || []).filter((v) => String(v.app || v.id).startsWith('backup')).pop(), foot = Math.min(...all(x('rec.done')).map((id) => box(id)[1]));
    const own = [...b.RECOVERY.split('-'), 'XXXXX'].map((g) => all(g).map(box).pop());
    const cut = own.filter((r) => !r || r[1] + r[3] > foot + 1 || (w && (r[0] < w.x || r[0] + r[2] > w.x + w.w || r[1] < w.y)));
    const low = all(x('rec.done')).map(box).filter((r) => w && r[1] + r[3] + 6 > w.y + w.h - 8);      // nor are the buttons cut by the window
    step(`${what} is seen whole`, own.length === 9 && !cut.length && foot < Infinity && !low.length, JSON.stringify({ foot, low, own, w: w && [w.x, w.y, w.w, w.h] }));
  };
  const tab = (k) => click(t(`backup.tab${k}`), 0), pass = t('backup.pass.ask'), fresh = t('backup.pass.new'), again = t('backup.pass.again'), pin = t('safes.cfg.pin.field');
  const flows = {
    // a disk that had the encryption of before: what it costs, how they will open, and the first set
    async first() {
      b.key(null); b.load('one'); b.set('3f0a91c2', { encrypted: true, locked: false }); await sleep(400);
      await click(t('backup.change'), -1); await click(x('card.better')); await sleep(700);
      await shot('what the new encryption costs');
      await foot(x('move.next')); await shot('how they open: a password');
      await click(x('mode.both')); await shot('both together: no key yet');
      b.key({ pin: false }); await sleep(300); await shot('both together: a key without a PIN');
      b.key({ pin: true }); await sleep(300); await type(fresh, 16); await type(again, 16); await type(pin, 6); await shot('both together: everything is there');
      await foot(x('ok.make'));
      step('asked to make it with both', last()?.q.what === 'make' && last().q.mode === 'both' && last().fields.join() === 'password,pin,repeat', JSON.stringify(last()));
      b.op({ st: 'insert' }); await shot('it waits for the key');
      b.op({ st: 'touch', left: 1 }); await shot('a touch, and one more after it');
      b.op({ st: 'work' }); await shot('one moment');
      b.op({ st: 'recovery', recovery: b.RECOVERY }); await shot('the recovery key');
      const before = b.asked.length;
      whole('the recovery key'); await click(x('rec.done')); step('it cannot be skipped', shown(x('rec.title')) && b.api.keysOp().st === 'recovery');
      await typeBack(); await shot('the recovery key, typed back');
      await click(x('rec.done')); await sleep(300);
      const d = b.cfg.jobs[0].dests;
      step('a second destination in the same place, and the one before by hand', b.asked.length === before && d.length === 2 && d[0].keys === b.ID && d[0].encrypt && d[1].interval === 'manual' && !d[1].keys && d[0].path === d[1].path, JSON.stringify(d));
      b.answer(); b.set(d[0].id, { encrypted: true, keys: b.ID }); await sleep(300); await shot('the job with both');
    },
    // it doesn't fit beside the old ones: said before anything is asked, and what can be done instead
    async noroom() {
      b.key(null); b.load('one'); b.set('3f0a91c2', { encrypted: true, locked: false, free: 9e10, total: 1e12 }); b.patch({ keySets: [] }); await sleep(400);
      await click(t('backup.change'), -1); await click(x('card.better')); await sleep(700);
      await shot('it does not fit beside the old ones'); const k = b.asked.length; await foot(x('move.next')); step('without room it does not go on', !shown(x('mode.title')) && b.asked.length === k);
      await click(x('move.other')); await shot('another disk, encrypted'); await click(t('backup.cancel'));
    },
    // a new LordOS, after this computer was lost: the disk is plugged in, and nothing else is there
    async rescue() {
      const day = 86400, now = Math.round(Date.now() / 1000), found = (k) => [{ path: '/media/ana/Backup', folder: 'notebook-ana~9b1d22f7.v2', name: '', count: 48, last: now - 3 * day, encrypted: true, keys: b.WAYS(k) }];
      for (const how of ['recovery', 'both']) {
        b.key(how === 'both' ? { pin: true } : null); b.load('new'); b.patch({ keySets: [], look: null }); b.disk = null; await sleep(400);
        if (how === 'recovery') await shot('a new LordOS: no backups yet');
        await click(x('rescue.button')); if (how === 'recovery') await shot('looking at the disks');
        b.disk = found('both'); b.patch({ look: { busy: false, list: b.disk } }); await sleep(300); if (how === 'recovery') await shot('the disk has backups of the lost computer');
        await foot(x('rescue.ok'));
        if (how === 'recovery') { await shot('they open with both'); await click(x('useRecovery')); await type(x('recovery'), 47); await shot('the recovery key alone'); } else { await type(pass, 12); await type(pin, 6); await shot('the password and the key'); }
        await foot(x('ok.open')); const q = last();
        step(`${how}: asked to open what is on the disk`, q?.q.what === 'open' && q.q.proof === how && q.q.path === '/media/ana/Backup' && q.q.folder === 'notebook-ana~9b1d22f7.v2' && !q.q.job, JSON.stringify(q));
        if (how === 'both') { b.op({ st: 'touch', left: 0 }); await shot('one touch'); }
        b.patch({ keySets: [{ ...b.WAYS('both'), mine: false, open: 600, made: 0, computers: [{ name: 'notebook-ana', added: 0, this: false }] }] }); b.op({ st: 'done', set: b.ID }); await sleep(400);
        const j = b.cfg.jobs[b.cfg.jobs.length - 1], d = j.dests[0];
        step(`${how}: a job that only restores`, j.name === 'notebook-ana' && d?.interval === 'manual' && d.keys === b.ID && d.folder === 'notebook-ana~9b1d22f7.v2', JSON.stringify(j));
        b.answer(); b.set(d.id, { encrypted: true, keys: b.ID, count: 48, lastOk: now - 3 * day, oldest: now - 90 * day }); await sleep(600);
        if (how === 'recovery') {
          await shot('open: everything that was on the lost computer'); await click(t('backup.restoreAll')); await shot('restore everything?'); await click(t('backup.restoreAll'), -1);
          const r = b.calls.filter((c) => c[0] === 'restore').pop(); step('everything is asked for', r && r[2] === '' && r[3].job === j.id && r[3].dest === d.id, JSON.stringify(r));
          b.patch({ restore: { job: j.id, dest: d.id, id: r[1], count: 1, index: 1, current: '', files: 121840, keptBoth: 0, replaced: 0, errors: 0, links: 0, emptyKey: 0, failed: [], done: true, ok: true } }); await sleep(300); await shot('everything is back');
        } else {
          await tab('Jobs'); await shot('it is only to restore'); step('nothing there copies', !shown(t('backup.nowJob')) && shown(x('rescue.only')) && d.restoreOnly === true);
          await click(x('rescue.more')); await sleep(500); await shot('new ones on that disk: beside'); const before = b.asked.length;
          await foot(x('move.next')); await sleep(300); await shot('to open the new ones like those'); await type(pass, 12); await type(pin, 6); await foot(x('ok.join'));
          step('asked to join', b.asked.length > before && last()?.q.what === 'join' && last().q.job === j.id && last().q.proof === 'both', JSON.stringify(last()));
          b.patch({ keySets: b.st.keySets.map((s) => ({ ...s, mine: true })) }); b.op({ st: 'done', set: b.ID }); await sleep(400);
          const own = b.cfg.jobs[0].dests[0], old = b.cfg.jobs[b.cfg.jobs.length - 1].dests[0];
          step('and a destination of its own, with the old one as it was', own?.path === '/media/ana/Backup' && own.keys === b.ID && own.encrypt && !own.folder && !own.restoreOnly && old.restoreOnly && old.interval === 'manual' && old.folder === 'notebook-ana~9b1d22f7.v2', JSON.stringify([own, old]));
          b.answer(); await click(t('backup.cancel'), -1);
        }
        b.patch({ restore: null }); await tab('Jobs');
      }
    },
    // the same with backups that aren't encrypted, which is where nothing but the rule keeps them from being written on
    async plain() {
      const now = Math.round(Date.now() / 1000);
      b.key(null); b.load('new'); b.disk = [{ path: '/media/ana/Backup', folder: 'notebook-ana', name: '', count: 31, last: now - 86400, encrypted: false }]; b.patch({ keySets: [], look: null }); await sleep(400);
      await click(x('rescue.button')); await sleep(300); await foot(x('rescue.ok')); await sleep(400);
      const d = b.cfg.jobs[b.cfg.jobs.length - 1].dests[0];
      step('without keys: only to restore', d?.restoreOnly === true && d.interval === 'manual' && !d.encrypt && d.folder === 'notebook-ana', JSON.stringify(d));
      b.answer(); b.set(d.id, { count: 31, lastOk: now - 86400, oldest: now - 90 * 86400 }); await sleep(500);
      await shot('without keys: to restore'); step('none of them can be deleted', !shown(t('backup.delete')) && shown(t('backup.restoreAll')));
      await tab('Jobs'); await shot('without keys: its page'); step('and Back up everything has nothing to do', all(t('backup.nowAll')).length > 0 && b.calls.every((c) => c[0] !== 'runNow'));
      await click(x('rescue.drop'), 0); await shot('out of the list'); await foot(x('rescue.drop')); await sleep(300); step('it is out of the list', !b.cfg.jobs.some((j) => j.dests.some((q) => q.restoreOnly)));
      b.disk = null;
    },
    async open() {
      b.key({ pin: true }); b.keyed('both'); await sleep(400); await shot('a destination that is encrypted');
      await tab('Restore'); await shot('restore: closed');
      await click(x('do.openIt')); await shot('to open them: the password and the key');
      await type(pass, 12); await type(pin, 6); await foot(x('ok.open'));
      step('asked to open it', last()?.q.what === 'open' && last().q.proof === 'both' && last().fields.join() === 'proofPassword,proofPin', JSON.stringify(last()));
      b.op({ st: 'error', code: 'wrong' }); await shot('that is not it');
      await click(x('useRecovery')); await type(x('recovery'), 47); await shot('with the recovery key');
      await foot(x('ok.open')); step('with the recovery key alone', last()?.q.proof === 'recovery' && last().fields.join() === 'proofRecovery', JSON.stringify(last()));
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
      await foot(x('ok.recovery')); b.op({ st: 'recovery', recovery: b.RECOVERY }); await shot('another recovery key: what it does not undo'); whole('another recovery key'); await click(t('backup.cancel'));
      step('given up: nothing changed', b.api.keysOp().code === 'cancelled');
      await beside(x('mode.both'), t('backup.change'), x('opensWith')); await click(x('mode.password')); await type(pass, 12); await shot('from both to a password'); await click(t('backup.cancel')); await click(t('backup.protect.done'));
    },
    // a change with more keys than the one at hand: they go on without being asked for, and one that was lost or stolen is left out by its name
    async others() {
      const stays = x('others.stays'), leave = x('others.out'), said = (k) => [...P.texts].some(([, s]) => bare(s).includes(bare(x(k)))), keyOut = x('err.key-out');
      const sheet = async () => { await beside(x('mode.password'), t('backup.change'), x('opensWith')); await sleep(300); };
      const fill = async () => { await down(fresh, 30); await type(pass, 12); await type(t('passwords.fido.pinOptional'), 6); await type(fresh, 16); await type(again, 16); };
      b.key({ pin: true }); b.keyed('three'); await sleep(400); await click(x('change'));
      await sheet(); await shot('a new password: the keys go on'); step('every key is there by its name, and nothing is asked of it', all(stays).length === 3 && all(leave).length === 3 && all(pin).length <= 1, JSON.stringify([all(stays).length, all(pin).length]));
      await fill(); await down(stays); await foot(x('ok.password'));
      step('without leaving any out', last()?.q.change === 'password' && last().q.out === undefined && last().fields.join() === 'password,proofPassword,proofPin,repeat', JSON.stringify(last()));
      b.op({ st: 'error', code: 'cancelled' }); await sleep(300);
      await fill(); await down(stays); await click(leave, 1); await down(stays); await shot('one of them is left out'); step('what leaving it out means is said', said('others.outWhy') && said('do.removeWhy'));
      await foot(x('ok.password')); step('asked to remove it, by its own id', last()?.q.out === b.st.keySets[0].ways[1].id && last().q.seen === b.st.keySets[0].sha, JSON.stringify(last()));
      b.op({ st: 'touch', left: 0 }); await sleep(200); b.op({ st: 'error', code: 'key-out', way: b.st.keySets[0].ways[1].id }); await shot('the one that is left out was plugged in');
      step('it is refused by its name', [...P.texts].some(([, s]) => bare(s).includes('La del cajón') && bare(s).includes(bare(keyOut))));
      await fill(); await foot(x('ok.password')); const set = b.st.keySets[0]; b.op({ st: 'work' }); await sleep(200);
      b.patch({ keySets: [{ ...set, n: 3, sha: `${set.sha.slice(1)}0`, ways: set.ways.filter((w) => w.name !== 'La del cajón') }] }); b.op({ st: 'done', set: b.ID }); await shot('who opens them now');
      step('who is in it is shown, from the new set', shown(x('others.now')) && !shown('La del cajón') && all('La de la oficina').length > 0); await click(t('backup.protect.done')); await sleep(300);
      // two with the same name are told apart by their dates
      b.keyed('twins'); await sleep(400); await click(x('change')); await sheet(); await down(stays); await shot('two with the same name'); step('each one with its date', [...P.texts].filter(([, s]) => bare(s).includes(bare(x('withPin')))).length >= 4);
      await click(t('backup.cancel')); await sleep(300); b.patch({ keySets: [set] }); await sleep(300);
      // somebody changed a key in the disk's file, and took off another one
      b.patch({ keySets: [{ ...set, ways: set.ways.map((w) => (w.name === 'La de la oficina' ? { ...w, added: 0, odd: true } : w)), gone: ['La vieja'] }] }); await sleep(300); await down(x('opensWith')); await shot('two that cannot be checked');
      step('which ones is said', shown('La de la oficina · La vieja') && said('others.odd')); await click(t('backup.protect.done'));
    },
    async later() {
      b.key({ pin: true }); b.keyed('password', {}, { later: { mode: 'both', ways: [{ kind: 'both', pin: true }, { kind: 'recovery' }] } }); await sleep(400); await shot('a later set that this computer does not know');
      await click(x('do.openIt'), 0); await shot('to open that one'); await click(t('backup.cancel'));
      b.key(null); b.keyed('both', {}, { later: { mode: 'password', ways: [{ kind: 'password' }, { kind: 'recovery' }] } }); await sleep(400); await click(x('do.openIt'), 0); await shot('one that asks for less than before');
      step('it is said before anything is typed', shown(x('less', { what: x('mode.password.line') }))); await click(t('backup.cancel'));
      b.key({ pin: true, tries: 0 }); b.keyed('bare'); await sleep(300); await tab('Restore'); await click(x('do.openIt')); await shot('a key whose PIN is locked, and that opens with a touch');
      await foot(x('ok.open')); step('a locked PIN stops nobody who opens with a touch', last()?.q.proof === 'key' && last().fields.length === 0 && b.api.keysOp().st === 'work', JSON.stringify(last()));
      await click(t('backup.cancel')); await tab('Jobs');
    },
    async dest() {
      b.key(null); b.load('one'); b.patch({ keySets: [] }); await sleep(400);
      await click(t('backup.dests.add')); await click('Travel'); await click(t('backup.sheet.crypt')); await shot('a new destination, encrypted: the first');
      await foot(x('ok.make')); await click(x('mode.key')); await shot('a security key alone'); await click(t('backup.cancel')); await click(t('backup.cancel'));
      b.keyed('both'); await sleep(300); await click(t('backup.dests.add')); await click('Travel'); await click(t('backup.sheet.crypt')); await shot('a new destination, encrypted: as the others');
      await click(t('backup.sheet.add')); const d = b.cfg.jobs[0].dests; step('it opens as the others', d.length === 2 && d[1].keys === b.ID && d[1].encrypt, JSON.stringify(d));
    },
  };
  // a disk whose format doesn't stand a power cut: said where it is picked, and what to do when it takes no more
  flows.exfat = async () => {
    b.key(null); b.load('one'); b.patch({ keySets: [] }); b.keyed('both'); await sleep(400);
    await click(t('backup.dests.add')); await click('Stick'); await click(t('backup.sheet.plain')); await shot('an exFAT disk');
    step('it is said where it is picked, with the space that it takes', shown(`${t('backup.sheet.noLinks')}\n${t('backup.sheet.exfat')}`));
    await click(t('backup.sheet.crypt')); await shot('an exFAT disk, encrypted'); step('encrypted, what did not change is not copied again', shown(t('backup.sheet.exfat')));
    await click(t('backup.cancel'));
    const l = b.st.jobs[0].dests[0].last;
    b.set('3f0a91c2', { state: 'failed', last: { ...l, when: l.when + 60, ok: 0, error: 'backup.destUnwritable errno=EIO' } }); await sleep(400); await shot('the disk takes no more');
    step('and what to do', [...P.texts.values()].some((x) => bare(x).endsWith(t('backup.card.noMore'))));
  };
  // computers that changed them apart, and what can be wrong in the folder or in this computer's own copy
  flows.apart = async () => {
    const said = (s) => [...P.texts.values()].some((v) => bare(v).includes(bare(s))), left = t('errors.backup.keysLeftOut');
    b.key({ pin: true }); b.keyed('password', { outside: true }, { state: 'refused', why: 'backup.keysLeftOut' }); await sleep(400); await shot('this computer was left out');
    step('it is said', said(left)); await click(x('do.openIt'), 0); step('opening them is what puts it back in', shown(x('do.open')));
    await click(x('useRecovery')); await type(x('recovery'), 47); await shot('with the recovery key'); await foot(x('ok.open'));
    b.op({ st: 'error', code: 'password-needed' }); await sleep(300); await shot('back in with the recovery key: a new password'); step('why is said', shown(x('goesIn')) && shown(fresh));
    await click(t('backup.cancel'));
    // changed on a disk that this one hadn't seen
    b.keyed('both'); await sleep(300); await click(x('change')); await beside(x('mode.password'), t('backup.change'), x('opensWith')); await sleep(300);
    await type(pass, 12); await type(pin, 6); await type(fresh, 16); await type(again, 16); await foot(x('ok.password'));
    b.op({ st: 'error', code: 'changed', where: '/media/ana/Backup/LordOS-Backups/pc-ana~0a1b2c3d.v2', later: { ...b.WAYS('password'), n: 9 } }); await shot('another computer changed them first');
    await click(x('do.openIt')); await sleep(300); await shot('and it is opened from there'); step('with what opens that one', shown(x('do.open')) && !shown(pin));
    await type(pass, 12); await foot(x('ok.open')); step('that folder is the one asked', last()?.q.what === 'open' && last().q.folder === 'pc-ana~0a1b2c3d.v2' && last().q.job === undefined, JSON.stringify(last()?.q));
    b.op({ st: 'error', code: 'cancelled' }); await sleep(200); await click(t('backup.cancel')); await click(t('backup.protect.done'));
    // this computer lost its copy
    b.patch({ keySets: [] }); const id = b.cfg.jobs[0].dests[0].id;
    b.set(id, { state: 'refused', why: 'backup.keysLost', later: b.WAYS('password') }); await sleep(400); await shot('this computer lost its copy');
    await click(x('do.openIt'), 0); await shot('to go on'); step('joined, not only opened', shown(x('do.join'))); await click(t('backup.cancel'));
    b.set(id, { replaced: true }); await sleep(300); await click(x('do.openIt'), 0); await type(pass, 12); await shot('the only one there was replaced here');
    const asks = b.asked.length; await foot(x('ok.join')); step('nothing is asked before a yes', b.asked.length === asks && shown(x('replaced.body')));
    await click(x('replaced.ok')); /* what was typed stays */ await foot(x('ok.join')); step('and then it says so', last()?.q.what === 'join' && last().q.replaced === true, JSON.stringify(last()?.q));
    b.op({ st: 'error', code: 'cancelled' }); await sleep(200); await click(t('backup.cancel'));
    b.set(id, { why: 'backup.keysUnread', later: null, replaced: false }); await sleep(300); await shot('its copy cannot be read now');
    // the folder
    const bad = '2026-11-03-100000';
    b.keyed('password', {}, { why: '', state: 'idle', damaged: [{ id: bad, left: 'some' }], older: true, others: 2 }); await sleep(400); await shot('a damaged one, an earlier way and others');
    await click(t('backup.delete')); await shot('the damaged one is deleted: asked first'); step('it is asked', shown(t('backup.deleteTitle'))); await click(t('backup.cancel'));
    b.keyed('password', {}, { damaged: [{ id: bad, left: 'elsewhere' }], older: false, others: 0, unread: 2 }); await sleep(400); await shot('one that another computer can restore, and two that cannot be read now');
    step('it is said where it is restored, and nothing offers to delete it', shown(`${x('damaged.elsewhere')}\n${x('damaged.stays')}`) && shown(x('unread.title')) && !shown(t('backup.delete')));
    b.keyed('password', {}, { damaged: [{ id: bad, left: 'unknown' }], unread: 0 }); await sleep(400); await shot('one that cannot be told now'); step('nor this one, shut: it says to open them', shown(`${x('damaged.openFirst')}\n${x('damaged.stays')}`) && !shown(t('backup.delete')) && shown(x('do.openIt')));
    b.keyed('password', { open: 420 }, { damaged: [{ id: bad, left: 'unknown' }], unread: 0 }); await sleep(400); step('open, that would tell nothing more', shown(`${x('damaged.unknown')}\n${x('damaged.stays')}`) && !shown(t('backup.delete')) && !shown(x('do.openIt')));
    b.keyed('password', {}, { damaged: [], older: false, others: 0, newer: 1 }); await sleep(400); await shot('one of a newer LordOS'); step('nothing offers to delete it', shown(x('newer.title')) && !shown(t('backup.delete')));
  };
  // the smallest window, SCENE_WIN=480x360 SCENE_ONLY=small: every note of a card is read whole by scrolling, to the button under them
  if (H < 500) flows.small = async () => {
    b.keyed('password', {}, { why: '', state: 'idle', damaged: [{ id: '2026-11-03-100000', left: 'some' }, { id: '2026-11-04-100000', left: 'unknown' }], older: true, others: 2, unread: 2 }); await sleep(500);
    const first = `${x('damaged.some')}\n${x('damaged.body')}`, edit = t('backup.card.edit'), top = () => box(all(first).pop())?.[1], seen = [];
    for (let i = 0, was; i < 40; i++) { seen.push(top()); await shot(`small, ${i}`); was = top(); await down(first, -4); if (top() === was) break; }
    const r = box(all(edit).pop()), w = (sdk.windows.get() || []).filter((v) => String(v.app || v.id).startsWith('backup')).pop();
    step('the notes scroll to the end of the card', seen.length > 2 && !!r && r[1] + r[3] < w.y + w.h, JSON.stringify({ seen, r, w: [w.y, w.h] }));
  };
  // opened with lordos-backup (the end of the flows above, for its notice stays over the window)
  flows.terminal = async () => {
    b.keyed('two'); b.patch({ fromTerminal: 0 }); await sleep(400);
    b.patch({ fromTerminal: 1, keySets: b.st.keySets.map((s) => ({ ...s, open: 600 })) }); await until(t('backup.notify.terminalTitle')); await sleep(900); await shot('opened from the Terminal');
    await click(t('backup.notify.terminalLock')); step('its button shuts them', b.st.keySets.every((s) => !s.open), JSON.stringify(b.st.keySets)); await sleep(500);
  };
  (async () => {
    await sleep(2500);
    b.plug(sdk); b.load('one'); sdk.wm.open('backup');
    await sleep(1500);
    const w = (sdk.windows.get() || []).filter((v) => v.app === 'backup' || String(v.id).startsWith('backup')).pop();
    if (w) { sdk.wm.resize(w.id, W, H); sdk.wm.center(w.id); sdk.wm.focus(w.id); }
    await sleep(800);
    const only = JSON.parse(String(lord.fs.read(`${lord.fs.home()}/scene.json`, 'text'))).only;
    for (const [k, fn] of Object.entries(flows).filter(([k]) => !only || only.split(',').includes(k))) try { await fn(); } catch (e) { log(`${k} ended: ${e.message} missing`); }
    log('done');
  })();
})();
