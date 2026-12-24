// driver.js — goes after the theme bundle in tests/app_scene_headless.sh backup_safes_scene: Backups' page after a backup
// made with safes open (docs/ENCRYPTED-DISKS.md section 9): one with a copy from days ago, one from today, one never copied.
// The status is pushed by hand (__lordBackup), so nothing is copied. Run it in es and ar too.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const now = Math.floor(Date.now() / 1000);
  const st = {
    state: 'idle', battery: false, userPause: false, dest: '/media/scene/Backup Disk', destAvailable: true, destFree: 4e11, destTotal: 1e12, next: now + 2400, lastOk: now - 60,
    progress: { files: 0, totalFiles: 0, bytes: 0, totalBytes: 0, copied: 0, linked: 0, file: '' },
    last: { when: now - 60, ok: 1, id: 'x', files: 1200, copied: 10, linked: 1190, bytes: 5e8, errors: 0, secs: 12, error: null, machinesBusy: 0, machinesBusyNames: [], machinesLeftOut: 0,
      safesOpen: [{ name: 'Papers', copied: now - 3 * 86400 }, { name: 'Photos of the year', copied: now - 40 * 86400 }, { name: 'New', copied: 0 }] },
    restore: { done: false, ok: false, id: '', files: 0, keptBoth: 0, replaced: 0, skipped: 0, errors: 0, error: null, count: 0, index: 0, current: null, failedCount: 0, failed: [] },
    encryption: true, destEncrypted: false, encrypted: false, locked: false, unlock: { done: false, ok: false, error: '' },
  };
  (async () => {
    await sleep(3000);
    globalThis.__lordBackup(st);
    sdk.wm.open('backup');
    await sleep(2500);
    const all = [...P.texts.values()];
    for (const n of ['Papers', 'Photos of the year', 'New']) log(`${n} is said ${all.some((s) => s.replace(/^\u2068/, '').startsWith(n) && s.length > n.length + 5 && !s.includes('{')) ? 'done' : 'missing'}`);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-1.png`, { format: 'png' }) : null;
    log(`shot 1 page ${r && r.ok !== false ? 'saved' : 'failed'}`);
    log('done');
  })();
})();
