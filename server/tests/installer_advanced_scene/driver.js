// driver.js — goes after the theme bundle in tests/app_scene_headless.sh installer_advanced_scene (0.8.9.6.4, the
// installer's advanced install on Legacy BIOS and UEFI) over pre.js's made-up administration helper:
//   1. BIOS, #333's disk: "Beside what is there" says where GRUB goes; Advanced shows the templates, refuses the ones
//      the free space is too small for with a sentence, replaces Zorin OS with "Separate /home", asks for sda3's name,
//      then the summary lists every write and the dry run's answer; Install asks once more (person-only).
//   2. UEFI, a disk with Windows: "Server" in the free space, then "Start from scratch" with the editor's own sentences,
//      and a new partition's form (closed mount-point list, exact size and slider, the honest note about other folders).
// Nothing real is read or written. Lines start with "APP-SCENE"; SCENE_SIZE=1440x1000 suits it.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const shown = () => { const out = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (id && box(id)) out.push([id, s]); } return out; };
  const find = (pred) => { const hit = shown().find(([, s]) => (typeof pred === 'string' ? s === pred : pred(s))); return hit ? hit[0] : null; };
  const has = (pred) => !!find(pred);
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const clickAt = (id, x, y) => { ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const click = (id) => { const b = id && box(id); if (!b) return false; clickAt(id, b[0] + b[2] / 2, b[1] + b[3] / 2); return true; };
  const children = (pid) => [...P.parent.entries()].filter(([, p]) => p === pid).map(([c]) => c).filter((c) => box(c));
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(25); } };
  // the wheel over the step's page until a text is well inside the window
  const reveal = async (label) => {
    for (let i = 0; i < 40; i++) {
      const id = find(label), b = id && box(id);
      if (b && b[1] > 120 && b[1] + b[3] < 760) return;
      // any text of the page itself (right of the steps' list, inside the window)
      const hit = shown().find(([n]) => { const q = box(n); return q[0] > 440 && q[1] > 200 && q[1] < 700; });
      const anchor = hit && hit[0];
      const a = anchor && box(anchor);
      if (!a) return;
      ev('wheel', anchor, a[0] + 10, Math.min(Math.max(a[1] + 4, 200), 700), b && b[1] < 120 ? 1 : -1);
      await sleep(120);
    }
  };
  // a Field's input: the box right under its label
  const fieldUnder = async (label, text) => {
    await reveal(label);
    const id = find(label);
    const b = id && box(id);
    if (!b) return false;
    const x = b[0] + 40, y = b[1] + b[3] + 6 + 12;
    // the smallest node under that point that is not a text (the field itself)
    let best = null, area = Infinity;
    for (const node of new Set([...P.parent.keys(), ...P.parent.values()])) {
      if (P.texts.has(node)) continue;
      const q = box(node);
      if (q && x >= q[0] && x <= q[0] + q[2] && y >= q[1] && y <= q[1] + q[3] && q[2] * q[3] < area) { best = node; area = q[2] * q[3]; }
    }
    clickAt(best || id, x, y);
    await sleep(250);
    await type(text);
    await sleep(250);
    return true;
  };
  // the switch in front of a row's text
  const toggleBefore = async (label) => {
    await reveal(label);
    const id = find(label);
    const row = id && P.parent.get(id);
    const sw = row && children(row).find((c) => c !== id);   // the other child, wherever it sits (RTL too)
    return sw ? click(sw) : false;
  };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const t = sdk.t;
  // click each node showing a text until `done()` holds (an old copy of a text may still be laid out)
  const clickUntil = async (label, done) => {
    for (const [id] of shown().filter(([, x]) => x === label).reverse()) { click(id); await sleep(900); if (done()) return true; }
    return false;
  };
  const next = async () => { click(find(t('installer.next'))); await sleep(900); };
  (async () => {
    await sleep(2500);
    sdk.wm.open('installer');
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'installer');
    if (w) { sdk.wm.resize(w.id, 1040, 900); sdk.wm.center(w.id); }
    await sleep(800);
    await next(); await next(); await next();
    await sleep(800);
    // ---- 1. BIOS ----
    step('the disk is listed with what is on each partition', has((s) => s.includes('sda3') && s.includes('Zorin OS 17')) && has((s) => s.includes(t('installer.os.biosGrub'))));
    click(find('ATA ST3500418AS'));
    await sleep(900);
    step('BIOS: the note about Legacy BIOS mode', has(t('installer.disk.biosNote')));
    step('BIOS: "beside" is offered and says where GRUB goes', has(t('installer.disk.freeBootBios', { disk: '/dev/sda' })));
    step('BIOS: Advanced is offered', has(t('installer.disk.modeAdvanced')));
    await shot('bios-free');
    click(find(t('installer.disk.modeAdvanced')));
    await sleep(1200);
    step('the templates and "Start from scratch"', has(t('installer.adv.tpl.simple')) && has(t('installer.adv.tpl.home')) && has(t('installer.adv.tpl.server')) && has(t('installer.adv.tpl.scratch')));
    step('a template too big for the free space says why', has((s) => s.startsWith(t('installer.adv.tpl.tooSmall', { min: 'X', size: 'Y' }).split('X')[0])));
    step('an image with ext4 only says so', has(t('installer.adv.ext4Only')));
    step('the EFI partition on BIOS stays as it is', has((s) => s.startsWith(t('installer.adv.status.espBios'))));
    await shot('bios-advanced');
    // the space: Zorin's partition
    click(find((s) => s.startsWith(t('installer.adv.spaceFree', { size: '#' }).split('#')[0])));
    await sleep(700);
    const zor = find((s) => s.includes('sda3') && s.includes('Zorin OS 17') && s.includes('(') && s !== '');
    step('the space list offers Zorin\'s partition', !!zor);
    click(zor);
    await sleep(900);
    click(find(t('installer.adv.tpl.home')));
    await sleep(1200);
    step('the template filled the editor', has(t('installer.adv.tpl.applied')));
    step('sda3 reads "will be erased"', has(t('installer.adv.status.erased')));
    step('the boot code write is listed', has((s) => s.includes(t('installer.ch.bootcode', { disk: '/dev/sda' }))));
    step('sda3\'s name is asked for', has(t('installer.adv.typeName', { name: 'sda3' })));
    await shot('bios-template-home');
    await fieldUnder(t('installer.adv.typeName', { name: 'sda3' }), 'sda3');
    step('typed', P.inst && true, shown().filter(([, x]) => x.includes('sda3')).map(([, x]) => x).join(' | ').slice(0, 300));
    step('the switch was found', await toggleBefore(t('installer.manual.understand')));
    await sleep(600);
    await shot('bios-ready');
    await next();
    step('on to the user step', has(t('installer.user.fullname')));
    await fieldUnder(t('installer.user.fullname'), 'Ana Test');
    await fieldUnder(t('installer.user.pass'), 'x1');
    await fieldUnder(t('installer.user.pass2'), 'x1');
    await next();
    await sleep(1500);
    const pl = P.inst.plans.filter((x) => x && x.dryRun)[0] || {};
    step('the summary ran a dry run first', !!pl.dryRun);
    step('the plan: BIOS, sda3 deleted and typed, / swap /home', pl.boot === 'bios' && pl.delete === '3' && JSON.stringify(pl.typed) === '{"sda3":"sda3"}'
      && String(pl.create).split(',').map((c) => c.split(':')[0]).join() === 'root,swap,home' && pl.fs === 'root:ext4,home:ext4' && pl.swap === 0, JSON.stringify({ ...pl, password: undefined }));
    step('the dry run is listed', has(t('installer.dry.title')) && has((s) => s.includes(t('installer.dry.bootcode', { dev: '/dev/sda', length: '440' }))));
    await shot('bios-summary-dryrun');
    click(find(t('installer.summary.install')));
    await sleep(900);
    step('Install asks once more', has(t('installer.confirm.title')));
    await shot('bios-confirm');
    const cancels = shown().filter(([, s]) => s === t('installer.manual.cancel'));
    if (cancels.length) click(cancels[cancels.length - 1][0]);
    await sleep(600);
    step('no real install was sent', P.inst.plans.every((x) => x && x.dryRun === true));
    // ---- 2. UEFI with Windows ----
    click(find(t('installer.back'))); await sleep(700);
    click(find(t('installer.back'))); await sleep(900);
    P.inst.firmware = 'uefi';
    click(find(t('installer.disk.reload')));
    await sleep(1200);
    click(find('PC SN740 NVMe'));
    await sleep(900);
    const NAMES = { win: 'Windows', ms: 'Microsoft' };
    step('UEFI: the encrypted partition is named', has((s) => s.includes('nvme0n1p3') && s.includes(t('installer.os.bitlocker'))));
    step('the warnings sheet: BitLocker and self-encryption', has(t('installer.warn.bitlocker.title', NAMES)) && has(t('installer.warn.autoEncrypt.title', NAMES)));
    await shot('uefi-warnings');
    await clickUntil(t('installer.disk.modeAdvanced'), () => has(t('installer.adv.startFrom')));
    await sleep(500);
    await clickUntil(t('installer.adv.tpl.server'), () => has(t('installer.adv.tpl.applied')));
    await reveal(t('installer.manual.understand'));
    await sleep(800);
    step('UEFI: Server in the free space keeps the EFI partition', has((s) => s.includes(t('installer.ch.reuse', { part: '#', mount: '/boot/efi' }).split('#')[1].trim())));
    await shot('uefi-server');
    await toggleBefore(t('installer.manual.understand'));
    await sleep(500);
    await next();
    step('Next stays off until every warning is ticked', has(t('installer.manual.understand')) && !has(t('installer.user.fullname')));
    await toggleBefore(t('installer.warn.bitlocker.toggle', NAMES));
    await toggleBefore(t('installer.warn.autoEncrypt.toggle', NAMES));
    await sleep(500);
    await shot('uefi-warnings-read');
    await next();
    step('then it goes on', has(t('installer.user.fullname')));
    await next();
    await sleep(1500);
    const pu = P.inst.plans.filter((x) => x && x.dryRun && x.boot === 'uefi').pop() || {};
    step('the UEFI plan: Server, EFI partition kept, acks W1 W2', pu.espPart === 1 && pu.espFormat === false && JSON.stringify(pu.acks) === '["W1","W2"]'
      && String(pu.create).split(',').map((c) => c.split(':')[0]).join() === 'root,swap,varlog,home,varlib', JSON.stringify({ ...pu, password: undefined }));
    step('the summary repeats the warnings', has(t('installer.warn.summary', { disk: '/dev/nvme0n1', ...NAMES })));
    await shot('uefi-summary');
    click(find(t('installer.back'))); await sleep(700);
    click(find(t('installer.back'))); await sleep(900);
    await clickUntil(t('installer.adv.tpl.scratch'), () => has(sdk.errorText('install.manual.noRoot')) || has((x) => x.endsWith(sdk.errorText('install.manual.noRoot'))));
    await sleep(500);
    step('from scratch: the editor\'s own sentences', has((s) => s === sdk.errorText('install.manual.noRoot') || s.endsWith(sdk.errorText('install.manual.noRoot'))));
    await clickUntil(t('installer.manual.add'), () => has(t('installer.adv.mountLabel')));
    await reveal(t('installer.adv.mountHint'));
    step('a new partition: mount point, size, and the note about other folders', has(t('installer.adv.mountLabel')) && has(t('installer.manual.size')) && has(t('installer.adv.mountHint')));
    step('an image with xfs and btrfs: the file system with its note, no "ext4 only" line', has(t('installer.adv.fsLabel')) && has(t('installer.fs.ext4')) && !has(t('installer.adv.ext4Only')));
    await shot('uefi-scratch-add');
    log('done');
  })();
})();
