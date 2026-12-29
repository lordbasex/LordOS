// driver.js — goes after the theme bundle in tests/app_scene_headless.sh files_copyfail_scene (2026-12-24): Files over a real
// slow disk, on a throwaway VM: one of under 1 GB with FAT32 mounted on /media/$USER/STICK, holding keep.txt and lordos-test-disk (a loop image, or
// the kernel's scsi_debug with removable=1 delay=30 max_queue=1). A copy that has no room is refused at once and the reason
// stays; a drag onto the disk shows a + and copies; the bar says how much is written; its ✕ is heard at once, and in the end
// the folder shows what the disk holds. Run it with SCENE_DISKS=STICK: a scene sees no other disk (scene_nodisks.js). Lines start with "APP-SCENE" in the shell log. Files there named as ours are removed.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const vis = () => { const o = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (id && box(id)) o.push([s, id]); } return o; };
  const textId = (label) => { const l = vis().filter(([s]) => s === label); return l.length ? l[l.length - 1][1] : null; };
  const said = (part) => vis().some(([s]) => s.includes(part));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const T = (k, v) => sdk.t(k, v);
  const ctrlKey = async (k) => {
    globalThis.__lordKey(29, 1, 'Control', '', '', 2);
    globalThis.__lordKey(30, 1, k, k, k, 2); await sleep(30); globalThis.__lordKey(30, 0, k, '', '', 2);
    globalThis.__lordKey(29, 0, 'Control', '', '', 0); await sleep(300);
  };
  const mid = (id) => { const b = box(id); return [b[0] + b[2] / 2, b[1] + b[3] / 2]; };
  const click = async (id, wait = 700) => { const p = mid(id); ev('move', id, ...p); ev('down', id, ...p); ev('up', id, ...p); await sleep(wait); };
  let n = 0;
  const shot = async (name) => {
    n++;
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const open = async (path) => {
    for (const x of sdk.windows.get() || []) sdk.wm.close(x.id);
    await sleep(800);
    sdk.wm.open('files', { new: true, args: { path, view: 'list', nonce: Date.now() } });
    await sleep(2500);
  };
  const until = async (fn, ms) => { const t0 = Date.now(); while (Date.now() - t0 < ms) { if (fn()) return Date.now() - t0; await sleep(100); } return -1; };
  (async () => {
    await sleep(2500);
    const D = sdk.fs.volumes().find((v) => v.path.endsWith('/STICK'))?.path;
    const names = () => lord.fs.list(D).map((e) => e.name);
    const S = `${lord.fs.home()}/Src`;
    await open(S);
    await click(textId('Disk.img'));
    await ctrlKey('c');
    await open(D);
    await click(textId('keep.txt'));
    await ctrlKey('v');
    const ms = await until(() => said('Disk.img\u2069: '), 5000);
    step('no room: said at once', ms >= 0 && !names().includes('Disk.img'), `${ms} ms: ${vis().map(([s]) => s).find((s) => s.includes('Disk.img\u2069: '))}`);
    await sleep(5000);
    step('and still there 5 s later', said('Disk.img\u2069: '));
    await shot('refused');

    await open(S);
    const from = textId('Fits.bin'), side = textId('STICK');      // in the sidebar, or the disk's icon on the desktop
    if (side) {
      const a = mid(from), b = mid(side);
      ev('down', from, ...a); await sleep(50);
      ev('move', from, a[0] + 20, a[1]); await sleep(50);
      ev('move', side, ...b); await sleep(300);
      const pluses = () => vis().filter(([s]) => s === '+').length;
      const mod = async (name, code, down, flags) => { globalThis.__lordKey(code, down, name, '', '', flags); await sleep(200); return pluses(); };
      const n0 = pluses();
      const seen = [n0, await mod('Shift', 42, 1, 1), await mod('Shift', 42, 0, 0)];
      step('a drag onto the disk shows a +, none while Shift is held, the pointer still', n0 > 0 && seen[1] === n0 - 1 && seen[2] === n0, seen.join(' '));
      ev('move', from, a[0] + 20, a[1]); await sleep(300);
      const own = [pluses(), await mod('Alt', 56, 1, 4), await mod('Alt', 56, 0, 0)];
      step('onto its own folder none, one while the copy key is held', own[0] === n0 - 1 && own[1] === n0 && own[2] === n0 - 1, own.join(' '));
      ev('move', side, ...b); await sleep(300);
      await shot('drag');
      ev('up', side, ...b);
    } else {                                   // Luna's item view has no drag: pasted
      await click(from);
      await ctrlKey('c');
      await open(D);
      await click(textId('keep.txt'));
      await ctrlKey('v');
    }
    await until(() => lord.fs.jobs().length, 5000);
    await sleep(3000);
    const j = lord.fs.jobs()[0];
    step('it copies, and the bar says how much', !!j && !j.move && said(T('files.job.copying', { name: 'Fits.bin' })) && said(sdk.formatBytes(j.total)), j ? `${j.bytes} of ${j.total}` : 'no job');
    await shot('bar');
    const bar = textId(T('files.job.copying', { name: 'Fits.bin' }));      // (Luna's own bar has no ✕: its label holds it all)
    const x = bar ? vis().filter(([s]) => s === '✕').map(([, id]) => id).pop() : 0;
    const t0 = Date.now();
    if (x) await click(x, 0); else sdk.cancelFileJob(j.id);
    await sleep(60);
    step('the ✕ is heard at once', said(T('files.job.cancelling')));
    await shot('cancelling');
    const gone = await until(() => !lord.fs.jobs().length, 60000);
    step('the cancel ends within 10 s', gone >= 0 && gone < 10000, `${Date.now() - t0} ms`);
    await open(D);
    step('the folder shows what the disk holds', !names().includes('Fits.bin') && !textId('Fits.bin') && !!textId('keep.txt'), names().join(' '));
    step('the original is there', lord.fs.stat(`${S}/Fits.bin`).size === 150 * 1048576);
    await shot('after');
    for (const w of sdk.windows.get() || []) sdk.wm.close(w.id);
    await sleep(800);
    sdk.fileJobErrors.set([]);
    sdk.transferFiles([`${S}/Disk.img`], D, false);
    step('with no Files window, a notification says what failed', (await until(() => said('Disk.img\u2069: '), 5000)) >= 0);
    await shot('notified');
    log('end');
  })();
})();
