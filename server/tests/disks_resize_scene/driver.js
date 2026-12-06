// driver.js — goes after the theme bundle in tests/app_scene_headless.sh disks_resize_scene (0.8.9.6.4, Disks' resize)
// over pre.js's made-up disks and administration helper:
//   1. the Windows laptop's disk: free space drawn where it is (after C: and at the end), not one gap at the end
//   2. Resize C:: min/max/used from the probe, a size typed, a refused size, the pending list, a second change and Undo
//   3. Apply: the dry run's commands and writes, the destructive confirmation (person-only), the run with its log, the
//      Windows disk-check note, the report and the table backup saved in the home folder
//   4. the refusals with what to do: BitLocker, hibernated / Fast Startup, a dirty NTFS, an MBR disk, the running
//      system's disk, and the battery below 50 % at Apply
// Nothing real is read or written. Lines start with "APP-SCENE"; SCENE_SIZE=1440x1000 suits it.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const shown = () => { const out = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (id && box(id)) out.push([id, s]); } return out; };
  const find = (pred) => { const hit = shown().filter(([, s]) => (typeof pred === 'string' ? s === pred : pred(s))).pop(); return hit ? hit[0] : null; };
  const has = (pred) => !!find(pred);
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const clickAt = (id, x, y) => { ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const click = (id) => { const b = id && box(id); if (!b) return false; clickAt(id, b[0] + b[2] / 2, b[1] + b[3] / 2); return true; };
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(25); } };
  const key = async (k, code) => { globalThis.__lordKey(code, 1, k, '', '', 0); globalThis.__lordKey(code, 0, k, '', '', 0); await sleep(30); };
  let n = 0;
  const shot = async (name) => {
    n++;
    if (globalThis.SCENE_NOSHOTS) return;
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const t = sdk.t;
  const fb = sdk.formatBytes;
  const GIB = 1024 * 1048576;
  const first = (label) => { const hit = shown().find(([, s]) => s === label); return hit ? hit[0] : null; };
  // the sidebar's row comes first in the tree (a disk's or partition's title); a button's label is the only one
  const pick = async (label) => { const ok = click(first(label)); await sleep(700); return ok; };
  // a button or a dialog's text: the newest node showing it (a closed dialog's texts may still be in the maps)
  const press = async (label) => { const ok = click(find(label)); await sleep(700); return ok; };
  // the size field: the box right after the "New size" label (after it in reading order: left of it in Arabic); click it,
  // empty it and type
  const setSize = async (text) => {
    const lab = find(t('disks.resize.newSize'));
    const b = lab && box(lab);
    if (!b) return false;
    const rtl = sdk.direction && sdk.direction() === 'rtl';
    const x = rtl ? b[0] - 60 : b[0] + b[2] + 60, y = b[1] + b[3] / 2;
    let best = null, area = Infinity;
    for (const node of new Set([...P.parent.keys(), ...P.parent.values()])) {
      if (P.texts.has(node)) continue;
      const q = box(node);
      if (q && x >= q[0] && x <= q[0] + q[2] && y >= q[1] && y <= q[1] + q[3] && q[2] * q[3] < area) { best = node; area = q[2] * q[3]; }
    }
    // (a field that already has the keys may take the first click as a caret move only: try again until the text is in)
    // (the field has the keys when the dialog opens: the first try types straight into it)
    for (let k = 0; k < 4; k++) {
      if (k) clickAt(best || lab, x, y);
      await sleep(300);
      await key('End', 107);
      for (let i = 0; i < 14; i++) await key('Backspace', 14);
      await type(text);
      await sleep(400);
      if (has(text)) return true;
    }
    return false;
  };
  const resizeOf = async (partTitle) => {
    await pick(partTitle);
    const ok = await press(t('disks.resize.action')) || (await (async () => { click(find(t('disks.more'))); await sleep(500); return press(t('disks.resize.action')); })());
    await sleep(900);
    return ok;
  };
  const cancel = async () => { const c = shown().filter(([, s]) => s === t('disks.cancel')).pop(); if (c) click(c[0]); await sleep(500); };
  (async () => {
    await sleep(2500);
    sdk.wm.open('disks');
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'disks');
    if (w) { sdk.wm.resize(w.id, 1180, 900); sdk.wm.center(w.id); }
    await sleep(900);
    // ---- 1. free space where it is ----
    await pick('PC SN740 NVMe');
    const free = 30 * GIB + (512 * GIB - (317 * 1048576 + 230 * GIB + 700 * 1048576) - 33 * 512);
    step('the laptop disk is shown', has(t('disks.partTable')));
    step('Unallocated counts the gap after C: and the end, in place', has((s) => s.startsWith(t('disks.unallocated', { size: '#' }).split('#')[0]) && s.includes(fb(Math.floor(free / 1048576) * 1048576))),
      shown().filter(([, s]) => s.includes('GB')).map(([, s]) => s).slice(0, 8).join(' | '));
    await shot('free-space-in-place');
    // ---- 2. Resize C: ----
    step('Resize is offered for C:', await resizeOf('Windows'));
    step('the dialog asks the root side first', P.st.requests.some(([a, arg]) => a === 'disk-resize-probe' && arg === 'nvme0n1p3'));
    await sleep(600);
    step('min, max and data from the probe', has(t('disks.resize.min', { size: fb(68 * GIB) })) && has(t('disks.resize.max', { size: fb(230 * GIB) })) && has(t('disks.resize.used', { size: fb(61 * GIB) })));
    step('the Windows note and the probe\'s warnings', has(t('disks.resize.ntfsNote', { win: 'Windows' })) && has(sdk.statusText('disk.resize.backupFirst')));
    await setSize('20');
    step('a size under the minimum says so', has(t('disks.resize.why.tooSmall', { min: fb(68 * GIB), max: fb(230 * GIB) })));
    await shot('resize-too-small');
    await setSize('120');
    step('120 GB: shrinks, frees 80 GB after it', has(t('disks.resize.willShrink', { from: fb(200 * GIB), to: fb(120 * GIB), freed: fb(80 * GIB) })));
    await shot('resize-dialog');
    await press(t('disks.resize.add'));
    step('the pending list', has(t('disks.queue.title', { n: 1 })) && has(t('disks.queue.shrink', { part: 'nvme0n1p3', fs: 'NTFS', from: fb(200 * GIB), to: fb(120 * GIB) })));
    step('nothing written while building the list', !P.st.requests.some(([a]) => a === 'disk-resize'));
    // a second change of C: replaces the first; Undo brings it back
    await resizeOf('Windows');
    await setSize('150');
    await press(t('disks.resize.update'));
    step('a second change replaces the first', has(t('disks.queue.shrink', { part: 'nvme0n1p3', fs: 'NTFS', from: fb(200 * GIB), to: fb(150 * GIB) })) && has(t('disks.queue.title', { n: 1 })),
      shown().filter(([, s]) => s.includes('nvme0n1p3') || s.startsWith(t('disks.queue.title', { n: '#' }).split('#')[0])).map(([, s]) => s).join(' | '));
    await press(t('disks.queue.undo'));
    step('Undo Last goes back to 120 GB', has(t('disks.queue.shrink', { part: 'nvme0n1p3', fs: 'NTFS', from: fb(200 * GIB), to: fb(120 * GIB) })));
    await pick('PC SN740 NVMe');
    step('the bar shows the pending size', has(t('disks.pendingSize', { size: fb(120 * GIB) })));
    await shot('pending-list');
    // ---- 3. Apply ----
    await press(t('disks.queue.apply'));
    await sleep(1500);
    step('Apply ran a dry run first, nothing written', P.st.dryRuns === 1 && P.st.applies === 0 && P.st.requests.filter(([a]) => a === 'disk-resize').every(([, arg]) => arg.endsWith('\ndry')));
    step('the dry run lists the command and the table writes', has((s) => s.includes('ntfsresize --no-action')) && has(t('disks.log.gpt', { entry: 3, copy: t('disks.log.copyPrimary'), from: Math.round((317 * 1048576 + 200 * GIB) / 512) - 1, to: Math.round((317 * 1048576 + 120 * GIB) / 512) - 1 })));
    step('it says the dry run passed', has(t('disks.apply.dryOk')));
    await shot('apply-dry-run');
    await press(t('disks.apply.go'));
    step('the destructive confirmation', has(t('disks.apply.confirmTitle', { n: 1 })) && has(t('disks.apply.confirmDetail')));
    step('still nothing written', P.st.applies === 0);
    await shot('apply-confirm');
    // the confirmation's own button (the last "Apply Changes" on screen)
    const goes = shown().filter(([, s]) => s === t('disks.apply.go'));
    click(goes[goes.length - 1][0]);
    await sleep(1400);
    step('it runs, with the phase', has((s) => s.startsWith(t('disks.apply.step', { n: 1, total: 1 }))));
    await shot('apply-running');
    await sleep(4000);
    step('applied once, with the reviewed tag', P.st.applies === 1 && P.st.requests.some(([a, arg]) => a === 'disk-resize' && arg === `nvme0n1p3\n${120 * GIB}\nnvme0n1-scene-${200 * GIB}\napply`));
    step('finished, with the Windows disk-check note', has(t('disks.apply.doneTitle')) && has(t('disks.apply.windowsCheck', { win: 'Windows' })));
    step('the log has the commands and the table backup', has((s) => s.includes('sgdisk')) && has(t('disks.log.backup', { name: 'gpt-nvme0n1-20261206-010203.backup' })));
    await shot('apply-done');
    await press(t('disks.apply.saveReport'));
    const rep = (lord.fs.list(lord.fs.home()) || []).find((f) => /^disks-resize-\d{8}-\d{6}\.txt$/.test(f.name));
    let repText = '';
    try { repText = rep ? lord.fs.read(`${lord.fs.home()}/${rep.name}`) : ''; } catch (e) { /* none */ }
    step('the report is in the home folder with every line', !!rep && repText.includes('Mode: apply') && repText.includes('ntfsresize') && repText.includes('Result: ok'), rep && rep.name);
    await press(t('disks.apply.saveBackup'));
    const bk = (lord.fs.list(lord.fs.home()) || []).find((f) => f.name === 'gpt-nvme0n1-20261206-010203.backup');
    step('the table backup is saved as bytes', !!bk && bk.size === 16, bk && bk.size);
    await shot('report-saved');
    await press(t('disks.done'));
    step('the pending list is empty after it worked', !has(t('disks.queue.title', { n: 1 })));
    // ---- 4. refusals, each with what to do ----
    await pick('WDC WD10EZEX');
    await shot('data-disk');
    const refusal = async (title, code, help, name) => {
      await resizeOf(title);
      await sleep(400);
      step(`${name}: the sentence and what to do`, has(sdk.errorText(code)) && has(t(help, { win: 'Windows' })), shown().filter(([, s]) => s.length > 60).map(([, s]) => s.slice(0, 60)).slice(-3).join(' | '));
      await shot(`refuse-${name}`);
      await cancel();
    };
    await refusal(t('disks.partNumber', { n: 2 }), 'disk.resize.bitlocker', 'disks.resize.help.bitlocker', 'bitlocker');
    await refusal('Games', 'disk.resize.hibernated', 'disks.resize.help.hibernated', 'hibernated');
    await refusal('Photos', 'disk.resize.ntfsDirty', 'disks.resize.help.dirty', 'dirty');
    await pick('SanDisk Ultra');
    await refusal('STICK', 'disk.resize.notGpt', 'disks.resize.help.mbr', 'mbr');
    step('an MBR disk is refused without asking root', !P.st.requests.some(([a, arg]) => a === 'disk-resize-probe' && arg === 'sdb1'));
    await pick('QEMU HARDDISK');
    await refusal(`vda2 · ${fb(63 * GIB)} · /`, { code: 'disk.systemDisk', params: { name: 'vda' } }, 'disks.resize.help.system', 'system');
    // the battery: grow Ubuntu's ext4, refused at Apply (the dry run never needs the battery)
    P.st.battery = true;
    await pick('WDC WD10EZEX');
    await resizeOf('Ubuntu');
    await sleep(400);
    step('battery below 50 %: the probe warns', has(sdk.statusText('disk.resize.batteryLow')));
    await setSize('350');
    step('grow to 350 GB', has(t('disks.resize.willGrow', { from: fb(300 * GIB), to: fb(350 * GIB), freed: fb(50 * GIB) })));
    await press(t('disks.resize.add'));
    await press(t('disks.queue.apply'));
    await sleep(1200);
    await press(t('disks.apply.go'));
    const go2 = shown().filter(([, s]) => s === t('disks.apply.go'));
    click(go2[go2.length - 1][0]);
    await sleep(1500);
    step('battery: refused, with what to do', has(t('disks.apply.failedTitle')) && has(sdk.errorText('disk.resize.battery pct=38')) && has(t('disks.resize.help.battery')));
    step('the change stays pending', P.st.applies === 1);
    await shot('refuse-battery');
    log('done');
  })().catch((e) => log(`driver error ${e && e.stack || e} missing`));
})();
