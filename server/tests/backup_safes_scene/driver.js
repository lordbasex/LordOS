// driver.js — goes after the theme bundle in tests/app_scene_headless.sh backup_safes_scene: Backups' page after a backup
// made with safes open (docs/ENCRYPTED-DISKS.md section 9): one with a copy from days ago, one from today, one never copied.
// The status is pushed by hand (__lordBackup), so nothing is copied. Run it in es and ar too.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const now = Math.floor(Date.now() / 1000);
  const dest = { id: '3f0a91c2', state: 'idle', why: '', available: true, checking: false, free: 4e11, total: 1e12, encrypted: false, locked: false, unreadable: false, sameDisk: false, next: now + 2400,
    lastOk: now - 60, seen: now, late: false, count: 1, oldest: now - 60, progress: null, unlock: null, check: null,
    last: { when: now - 60, ok: 1, id: 'x', files: 1200, copied: 10, linked: 1190, bytes: 5e8, errors: 0, secs: 12, error: null, missing: [], machinesBusy: 0, machinesBusyNames: [], machinesLeftOut: 0,
      safesOpen: [{ name: 'Papers', copied: now - 3 * 86400 }, { name: 'Photos of the year', copied: now - 40 * 86400 }, { name: 'New', copied: 0 }] } };
  const st = { state: 'idle', battery: false, userPause: false, encryption: true, rev: 1, off: false, settings: 'ok', now: [], choices: [], restore: { done: false, ok: false, id: '', job: '', dest: '' },
    jobs: [{ id: '00000000', dests: [dest] }] };
  // the settings of that only job: nothing is read or saved
  const cfg = { version: 1, rev: 1, pauseOnBattery: true, off: false, jobs: [{ id: '00000000', name: '', icon: 'home', sources: [''], exclude: [], dests: [{ id: dest.id, path: '/media/scene/Backup Disk', include: null, interval: 'hourly', at: null, encrypt: false }] }] };
  lord.backup = { ...lord.backup, status: () => st, config: (o) => (o?.jobs ? JSON.parse(JSON.stringify(cfg)) : { dest: '/media/scene/Backup Disk' }), configure: () => {}, list: () => [] };
  (async () => {
    await sleep(3000);
    globalThis.__lordBackup(st);
    sdk.wm.open('backup');
    await sleep(2500);
    const all = [...P.texts.values()].flatMap((s) => s.split('\n'));
    for (const n of ['Papers', 'Photos of the year', 'New']) log(`${n} is said ${all.some((s) => s.replace(/^\u2068/, '').startsWith(n) && s.length > n.length + 5 && !s.includes('{')) ? 'done' : 'missing'}`);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-1.png`, { format: 'png' }) : null;
    log(`shot 1 page ${r && r.ok !== false ? 'saved' : 'failed'}`);
    log('done');
  })();
})();
