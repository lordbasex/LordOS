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
    // folders and files of other disks (docs/BACKUP-JOBS.md 17), in the words of a person who writes in Spanish
    async outside() {
      const D = (name) => ({ name, dir: true, size: 0, mtime: 1798400000 }), F = (name, size) => ({ name, dir: false, size, mtime: 1798300000 });
      const now = Math.round(Date.now() / 1000), day = 86400, clean = (o) => { for (const k of Object.keys(o)) delete o[k]; };
      clean(b.tree); clean(b.sizes); clean(b.files);
      Object.assign(b.tree, { '': [D('Documentos'), D('Descargas'), D('Imágenes'), D('Videos'), F('presupuesto.ods', 348160), D('.config')], Documentos: [D('Clientes'), D('Facturas'), F('contrato.odt', 49152)] });
      Object.assign(b.sizes, { '': [2.32e11, true], Documentos: [6.2e9, true], 'Documentos/Clientes': [2.1e9, true], 'Documentos/Facturas': [1.3e9, true] });
      Object.assign(b.out.list, { '/': [D('home'), D('mnt'), D('srv')], '/srv': [D('datos')], '/mnt': [D('archivo')], '/srv/datos': [D('Código'), D('Música'), D('Copias de Ana'), F('contabilidad.ods', 812000)],
        '/srv/datos/Código': [D('app'), D('sitio'), D('pruebas'), F('LEEME.md', 2048)], '/mnt/archivo': [D('Fotos'), D('Escaneos')], '/mnt/archivo/Fotos': [D('2025'), D('2026')] });
      Object.assign(b.out.size, { '/srv/datos/Código': [4.1e10, true], '/srv/datos/Código/app': [2.2e10, true], '/srv/datos/Código/sitio': [1.4e10, true], '/srv/datos/Código/pruebas': [5e9, true], '/srv/datos/Código/LEEME.md': [2048, true],
        '/mnt/archivo/Fotos': [1.86e11, true], '/srv/datos/contabilidad.ods': [812000, true] });
      b.volumes.splice(0, 9, { path: '/media/ana/Respaldo', name: 'Respaldo', fs: 'ext4', total: 8e12, free: 3.9e12 }, { path: '/media/ana/Viaje', name: 'Viaje', fs: 'ext4', total: 1e12, free: 5.35e11 });
      const part = (m, label, size, free) => ({ mountpoint: m, label, fstype: 'ext4', fssize: size, avail: free });
      b.disks.splice(0, 9, { name: 'nvme0n1', system: true, removable: false, transport: 'nvme', partitions: [{ mountpoint: '/' }] },
        { name: 'sda', system: false, removable: false, transport: 'sata', partitions: [part('/srv/datos', 'Datos', 4e12, 1.7e12)] }, { name: 'sdb', system: false, removable: false, transport: 'sata', partitions: [part('/mnt/archivo', 'Archivo', 2e12, 6.1e11)] },
        { name: 'sdc', system: false, removable: true, transport: 'usb', partitions: [{ mountpoint: '/media/ana/Respaldo' }] }, { name: 'sdd', system: false, removable: true, transport: 'usb', partitions: [{ mountpoint: '/media/ana/Viaje' }] });
      // each at its own time: the second one every day at 21:30, the personal one at 8:00
      const at_ = (h, m) => { const d = new Date(now * 1000); d.setHours(h, m, 0, 0); let x = d.getTime() / 1000; if (x > now) x -= day; return x; };
      const night = at_(21, 30), morning = at_(8, 0);
      const place = (n, path, more) => ({ n: 41870000 + n, path, uuid: 'x', sub: 'x', ...more });
      const CODE = place(1, '/srv/datos/Código'), PHOTOS = place(2, '/mnt/archivo/Fotos'), BOOK = place(3, '/srv/datos/contabilidad.ods', { file: true });
      const cd = (id, path, more) => ({ id, path, include: null, interval: 'daily', at: null, encrypt: false, ...more });
      const st = (id, more = {}) => ({ ...b.st.jobs[0].dests[0], id, state: 'idle', why: '', available: true, checking: false, progress: null, late: false, encrypted: false, locked: false, next: 0, ...more });
      const last = (when, more) => ({ ...b.st.jobs[0].dests[0].last, when, ok: 1, errors: 0, files: 48210, bytes: 8.5e7, error: '', missing: [], safesOpen: [], ...more });
      const has = (p, more) => ({ n: p.n, state: 'copied', why: '', copied: now - 1500, error: '', ...more });
      const full = (more) => st('3f0a91c2', { next: more?.state === 'nosource' ? 0 : now - 1500 + 3600, free: 3.9e12, total: 8e12, lastOk: now - 1500, count: 23, oldest: now - 41 * day, last: last(now - 1500), places: [CODE, PHOTOS, BOOK].map((p) => has(p)), ...more });
      const load = async (dests, sources = ['Documentos/Clientes', CODE, PHOTOS, BOOK]) => {
        b.load('one');
        b.edit((c) => ({ ...c, jobs: [{ ...c.jobs[0], sources: [''], exclude: [], dests: [cd('77c1b0e4', '/media/ana/Viaje', { at: '08:00' })] },
          { id: '9b1d22f7', name: 'Trabajo', icon: 'code', sources, exclude: [`.lordos-places/${CODE.n}/pruebas`], dests: dests.map((d) => cd(d.id, d.id === '3f0a91c2' ? '/media/ana/Respaldo' : '/srv/datos/Copias de Ana', d.id === '3f0a91c2' ? { interval: 'hourly' } : { uuid: 'x', at: '21:30' })) }] }));
        b.patch({ jobs: [{ id: '00000000', dests: [st('77c1b0e4', { free: 5.35e11, total: 1e12, lastOk: morning, next: morning + day, count: 31, last: last(morning) })] }, { id: '9b1d22f7', dests }] });
        await sleep(500); await job('Trabajo');
      };
      const second = st('b83e02d9', { free: 1.7e12, total: 4e12, lastOk: night, count: 9, next: night + day, oldest: now - 9 * day, last: last(night), places: [CODE, PHOTOS, BOOK].map((p) => has(p, { copied: night })) });
      await load([full(), second]); await shot('page: folders of other disks');
      await click(t('backup.change'), 0); await shot('sheet: what is copied');
      await click(t('backup.sheet.addOutside')); await shot('the file dialog on another disk');
      sdk.wm.open('backup'); await click(t('shell.dialog.cancel'), 'new');
      // refused, each in its words
      const NO = { 'Nube del trabajo': 'sourceNotLocal', 'Carpeta de Luis': 'sourceNotYours', 'Caja abierta': 'sourceInSafe', 'Copias viejas': 'sourceIsBackup' };
      const was_ = b.out.list['/srv/datos']; b.out.list['/srv/datos'] = Object.keys(NO).map(D);
      for (const k of Object.keys(NO)) { await click(t('backup.sheet.addOutside')); await sleep(300); await click(k, 'new'); await click(t('shell.picker.chooseFolder'), 'new'); }
      await click(t('backup.sheet.save')); b.answer((p) => { const k = Object.keys(NO).find((x) => p.endsWith(`/${x}`)); return k ? `backup.${NO[k]}` : ''; }); await sleep(300); await shot('sheet: refused, and why');
      b.out.list['/srv/datos'] = was_;
      await click(t('backup.cancel'), 'new');
      const gone = { state: 'kept', why: 'away', copied: now - 3 * day }, archive = b.disks[2];
      b.disks.splice(2, 1);
      await load([full({ lastOk: now - 3 * day, places: [has(CODE), has(PHOTOS, gone), has(BOOK)] }), { ...second, state: 'idle' }]); await shot('page: one of its disks is not connected');
      b.disks.splice(2, 0, archive);
      await load([full({ lastOk: now - 3 * day, places: [has(CODE, { state: 'kept', why: 'empty', copied: now - 3 * day }), has(PHOTOS), has(BOOK)] }), second]); await shot('page: a folder that is empty now');
      await load([full({ last: last(now - 1500, { machinesStarted: ['Pruebas'], errors: 1 }), lastOk: now - 1500 }), second]); await shot('page: a machine turned on while it was copied');
      await load([full({ state: 'nosource', lastOk: now - 3 * day, last: last(now - 3 * day) })], [CODE, PHOTOS]); await shot('page: none of its disks is there');
      await load([full()]);
      await click(t('backup.dests.add')); await click('Datos', 'new'); await shot('destination: a disk that the system connects');
      await click(t('backup.sheet.add')); b.answer((p) => (p === '/srv/datos' ? 'backup.destNotYours' : '')); await sleep(300); await shot('destination: refused');
      await click(t('backup.sheet.some')); await sleep(900); await mark('Código'); await mark('contabilidad.ods'); await sleep(300); await shot('destination: what of it is copied there');
      await click(t('backup.cancel'), 'new');
      // restoring: at the top of the backup, what was on other disks has its own rows
      const was = (p, name, more) => ({ name: `.lordos-places/${p.n}`, dir: !p.file, size: p.file ? 812000 : 0, mtime: now - 3 * day, place: { n: p.n, name, path: p.path, state: 'copied', copied: now - 1500, away: false, ...more } });
      Object.assign(b.files, { '': [D('Documentos'), was(CODE, 'Código'), was(PHOTOS, 'Fotos', { state: 'kept', copied: now - 3 * day, away: true }), was(BOOK, 'contabilidad.ods')],
        [`.lordos-places/${CODE.n}`]: [D('app'), D('sitio'), F('LEEME.md', 2048)] });
      await load([full({ lastOk: now - 3 * day, places: [has(CODE), has(PHOTOS, gone), has(BOOK)] }), second]);
      await tab('Restore'); await job('Trabajo'); await sleep(500); await shot('restore: the home first'); await click(`${t('backup.restore.outside')} (${sdk.formatNumber(3, 0)})`, 'new'); await click('Fotos', 'new'); await shot('restore: what was on other disks');
      await click(t('backup.restoreItem', { name: 'Fotos' })); await shot('restore: its disk is not connected');
      await click(t('shell.dialog.cancel'), 'new');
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
