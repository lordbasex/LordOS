// driver.js — goes after the theme bundle in tests/app_scene_headless.sh backup_jobs_scene: Backups' window with jobs, over
// a made-up lord.backup (standin.js). SCENE_SET=states: each state of fixtures/backup-status-jobs.json, the three pages;
// found: the backups that are on a disk and that no job makes, and encryption asked for where it can't be;
// sheets: a new job, a destination, what is asked before removing; words: three pictures, to run in every language; SCENE_WIN: the window's size. Run it with
// SCENE_SIZE=1300x860 in en, es, de and ar, dark and light, with SCENE_WIN=1120x720 and 980x640.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene, b = P.b, t = sdk.t;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const opt = JSON.parse(String(lord.fs.read(`${lord.fs.home()}/scene.json`, 'text')));
  const [W, H] = opt.win.split('x').map(Number);
  const bare = (s) => String(s).replace(/[\u2068\u2069]/g, '');
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const find = (label, at = -1) => {
    const all = [];
    for (const [raw, s] of P.texts) if (bare(s) === bare(label)) { const id = P.parent.get(raw), r = id && box(id); if (r) all.push(id); }
    if (at === 'new') return all.sort((x, y) => y - x)[0] || null;        // the one made last (a dialog over a sheet)
    all.sort((x, y) => box(x)[1] - box(y)[1] || x - y);
    return all.length ? all[at < 0 ? all.length + at : at] : null;
  };
  const ev = (type, id, x, y) => globalThis.__lordEvent(type, id, x, y, 0);
  const click = async (label, at, ms = 350) => {
    const id = find(label, at);
    if (!id) { log(`"${label}" missing`); return false; }
    const r = box(id), p = [r[0] + r[2] / 2, r[1] + r[3] / 2];
    ev('move', id, ...p); ev('down', id, ...p); ev('up', id, ...p);
    await sleep(ms);
    return true;
  };
  let n = 0;
  const shot = async (what) => {
    await sleep(250);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${++n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${what} ${r && r.ok !== false ? 'saved' : 'missing'}`);
  };
  let page = 'Jobs', cur = '';
  const tab = (k) => { page = k; return click(t(`backup.tab${k}`), 0); };
  // (a small window has the jobs in a list that opens: the one on the page, then the one wanted)
  const job = async (name) => {
    if (W >= 760 || page !== 'Jobs') { cur = name; return click(name, 0); }
    if (cur === name || (!cur && name === personal())) { cur = name; return true; }
    await click(cur, 0); cur = name;
    return click(name, 'new');
  };
  const personal = () => t('backup.job.personal');
  const kids = () => [...P.parent].reduce((m, [c, p]) => m.set(p, [...(m.get(p) || []), c]), new Map());
  // the mark beside a row's name in the tree: the row's checkbox is the sibling before its glyph
  const mark = async (name) => { const id = find(name); if (!id) { log(`"${name}" missing`); return; } const r = box(id); const row = P.parent.get(id); const c = kids().get(row).find((x) => { const q = box(x); return q && q[2] <= 22 && Math.abs(q[0] - r[0]) > 20 && x !== id && lord.getLayout(x)[2] < 20 && q !== null && kids().get(x)?.length === 1 && box(kids().get(x)[0])?.[2] === 14; }); if (!c) { log(`mark of "${name}" missing`); return; } const q = box(c); ev('down', c, q[0] + 7, q[1] + q[3] / 2); ev('up', c, q[0] + 7, q[1] + q[3] / 2); await sleep(300); };
  const sets = {
    async states() {
      for (const k of ['new', 'one', 'left', 'battery', 'silent', 'choosing', 'off', 'damaged', 'newer']) { b.load(k); await sleep(350); await job(k === 'left' ? 'Photos' : personal()); await shot(k); }
      b.load('busy'); await sleep(350);
      await job(personal()); await shot('busy: personal');
      for (const [i, name] of [[1, 'Work'], [2, 'Family photos'], [3, 'مستندات']]) { await job(name); await shot(`busy: job ${i}`); }
      await tab('Restore'); await job(personal());
      await shot('restore: page');
      b.load('restoring'); await sleep(350); await job('Work'); await shot('restore: restoring');
      b.load('restored'); await sleep(350); await shot('restore: restored');
      b.load('deleting'); await sleep(350); await shot('restore: deleting');
      await job(personal()); await click(t('backup.restore.dest', { name: 'Travel', what: t('backup.count', { count: 12 }) })); await click('Documents'); await shot('restore: a destination with a part, a folder picked');
      await tab('Settings'); await shot('settings');
    },
    // the places where a language's words are tight, in the smallest window: a card, "How often", the protection
    async words() {
      b.load('busy'); await sleep(350); await shot('busy: personal');
      await click(t('backup.card.edit'), 0); await shot('edit a destination'); await click(t('backup.cancel'));
      await click(t('backup.change'), -1); await shot('protection'); await click(t('backup.protect.done'));
    },
    async found() {
      b.load('damaged'); await sleep(350); await shot('damaged: the ones that are there');
      await click(t('backup.found.other')); await click('old-laptop-ana'); await shot('chosen: without a passphrase');
      await click('Work'); await shot('chosen: with one');
      await click(t('backup.found.use')); b.answer(); await sleep(400); await shot('taken: its passphrase');
      await click(t('backup.protect.done')); await shot('the card, going on with them');
      b.load('one'); await sleep(300);
      b.patch({ found: [{ dest: '3f0a91c2', folder: 'old-laptop-ana', name: '', count: 12, last: Math.round(Date.now() / 1000) - 9 * 86400, encrypted: false }] });
      b.set('3f0a91c2', { count: 0, oldest: 0, lastOk: 0, last: null }); await sleep(300); await shot('a destination with none of its own');
      await tab('Restore'); await shot('restore: none of its own'); await tab('Jobs');
      b.load('one'); await sleep(300); b.edit((c) => { c.jobs[0].dests[0].encrypt = true; return c; }); b.set('3f0a91c2', { state: 'locked', locked: true, encrypted: false }); await sleep(300);
      await shot('a passphrase asked for where there are backups without one');
      await click(t('backup.change'), -1); await shot('protection: leave it without one'); await click(t('backup.protect.done'));
      await tab('Restore'); await shot('restore: until it is decided'); await tab('Jobs');
      b.load('one'); await sleep(300); b.set('3f0a91c2', { state: 'refused', why: 'backup.folderIsLink' }); await sleep(300); await shot('a folder that is a link');
      b.load('one'); await sleep(300); { const l = b.st.jobs[0].dests[0].last; b.set('3f0a91c2', { state: 'failed', last: { ...l, ok: 0, error: 'backup.sourceChanged path=Documents,%20Pictures' } }); } await sleep(300); await shot('a folder to copy that is a link now');
      b.load('one'); await sleep(300); await click('⋯'); await click(t('backup.removeJob.menu')); await shot('removing a job');
    },
    async sheets() {
      b.load('one'); await sleep(350);
      await click(t('backup.newJob'));
      await shot('new job: personal');
      await click(t('backup.sheet.kind.code'));
      await shot('new job: work');
      await click(t('backup.sheet.addFolder')); await shot('the file dialog');
      sdk.wm.open('backup');
      await click(t('shell.dialog.cancel'), 'new');
      await click(t('backup.sheet.kind.home'), 'new'); await click(t('backup.sheet.next'));
      await shot('new job: where');
      await click('Data'); await click(t('backup.protect.withPass')); await shot('new job: same disk, with a passphrase');
      await click(t('backup.sheet.back')); await shot('back to the first sheet'); await click(t('backup.cancel'));
      await click(t('backup.dests.add'));
      await click('Travel'); await click(t('backup.sheet.some')); await sleep(700);
      await mark('Documents'); await mark('Pictures'); await mark('budget.ods');
      await shot('a destination: only what I choose');
      await click(t('backup.sheet.add')); await shot('being looked at');
      b.answer(() => 'backup.destUnwritable'); await sleep(300); await shot('refused: the sheet stays');
      await click(t('backup.cancel'));
      // (some languages say Change… and Edit… with one word: what is copied, the card, the protection)
      await click(t('backup.card.edit'), t('backup.card.edit') === t('backup.change') ? 1 : -1); await shot('edit a destination');
      await click(t('backup.removeDest.menu')); await shot('asked before removing it');
      await click(t('shell.dialog.cancel'), 'new'); await click(t('backup.cancel'));
      await click(t('backup.rename')); await shot('rename'); await click(t('backup.cancel'));
      await click(t('backup.change'), 0); await shot('what a job copies'); await click(t('backup.cancel'));
      b.load('busy'); await sleep(300);
      await click(t('backup.change'), -1); await shot('protection: locked');
      await click(t('backup.protect.done'));
      b.load('one'); await sleep(300); b.set('3f0a91c2', { count: 0, oldest: 0, lastOk: 0, last: null }); await sleep(300);
      await click(t('backup.change'), -1); await click(t('backup.protect.encrypt')); await shot('protection: a new passphrase');
      await click(t('backup.protect.done'));
      b.load('new'); await sleep(300); b.edit((c) => ({ ...c, jobs: [] })); b.patch({ jobs: [] }); await sleep(400); await shot('no jobs');
    },
  };
  (async () => {
    await sleep(2500);
    b.load('one');
    sdk.wm.open('backup');
    await sleep(1500);
    const w = (sdk.windows.get() || []).filter((x) => x.app === 'backup' || String(x.id).startsWith('backup')).pop();
    if (w) { sdk.wm.resize(w.id, W, H); sdk.wm.center(w.id); sdk.wm.focus(w.id); }
    await sleep(800);
    try { await sets[opt.set](); } catch (e) { log(`the scene ended: ${e.message} missing`); }
    log('done');
  })();
})();
