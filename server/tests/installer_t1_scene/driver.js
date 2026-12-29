// driver.js — goes after the theme bundle in tests/app_scene_headless.sh installer_t1_scene: a MacBook Pro with a T1 chip
// in the installer's Disk step (docs/ISO.md). The free space is chosen from the start; "Erase the disk" shows the warning
// with the free space one press away; Next stays off until its own tick; the plan then carries eraseAppleEfi and the
// summary repeats the warning; without free space it says how to make some; Advanced asks only when the EFI partition is
// erased; and on any other computer none of it shows and the plan has no such field. SCENE_SIZE=1440x1000, run it in es
// and ar too. Nothing real is read or written.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene, t = sdk.t;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const shown = () => { const out = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (id && box(id)) out.push([id, s]); } return out; };
  const all = (label) => shown().filter(([, s]) => (typeof label === 'string' ? s === label : label(s))).map(([id]) => id).reverse();
  const has = (label) => all(label).length > 0;
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = id && box(id); if (!b) return false; const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); return true; };
  const clickUntil = async (label, done) => { for (const id of all(label)) { click(id); await sleep(700); if (done()) return true; } return done(); };
  const children = (pid) => [...P.parent.entries()].filter(([, p]) => p === pid).map(([c]) => c).filter((c) => box(c));
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(25); } };
  const reveal = async (label) => {
    for (let i = 0; i < 40; i++) {
      const b = all(label).map(box)[0];
      if (b && b[1] > 120 && b[1] + b[3] < 800) return;
      const hit = shown().find(([n]) => { const q = box(n); return q[0] > 480 && q[0] < 1000 && q[1] > 200 && q[1] < 700; });
      const a = hit && box(hit[0]);
      if (!a) return;
      ev('wheel', hit[0], a[0] + 10, a[1] + 4, b && b[1] < 120 ? 1 : -1);
      await sleep(120);
    }
  };
  const toggleBefore = async (label) => {
    await reveal(label);
    const id = all(label)[0], row = id && P.parent.get(id), sw = row && children(row).find((c) => c !== id);
    if (sw) click(sw);
    await sleep(500);
    return !!sw;
  };
  const typeIn = async (placeholder, text) => { await reveal(placeholder); click(all(placeholder)[0]); await sleep(250); await type(text); await sleep(300); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const MAC = { mac: 'Mac', macos: 'macOS' };
  const T = (k, v) => t(`installer.t1.${k}`, { ...MAC, ...v });
  const user = () => has(t('installer.user.fullname'));
  const next = async () => { await clickUntil(t('installer.next'), () => false); await sleep(300); };
  const reload = async () => { await reveal(t('installer.disk.reload')); click(all(t('installer.disk.reload'))[0]); await sleep(900); };
  const pick = async () => { await reveal('AP0256J'); click(all('AP0256J')[0]); await sleep(700); };
  const mode = async (m) => { await reveal(t('installer.disk.modeLabel')); return clickUntil(t(`installer.disk.${m}`), () => has(m === 'modeErase' ? t('installer.disk.eraseText') : m === 'modeFree' ? t('installer.disk.freeUnderstand') : t('installer.adv.startFrom'))); };
  const erase = async () => { await toggleBefore(t('installer.disk.understand')); await typeIn('nvme0n1', 'nvme0n1'); };
  (async () => {
    await sleep(2500);
    sdk.wm.open('installer');
    await sleep(2000);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'installer');
    if (w) { sdk.wm.resize(w.id, 1040, 900); sdk.wm.center(w.id); }
    await sleep(800);
    for (let i = 0; i < 3; i++) { click(all(t('installer.next'))[0]); await sleep(800); }
    await pick();
    step('T1: the free space is chosen from the start, no warning', has(t('installer.disk.freeUnderstand')) && !has(T('title')));
    step('T1: "Erase the disk" is there', await mode('modeErase'));
    step('T1: the warning, what stops, how to get it back and the free space first', has(T('title')) && has(T('why')) && has(T('back')) && has(T('keepFree', { option: t('installer.disk.modeFree') })));
    await shot('erase-warning');
    const btn = all(t('installer.disk.modeFree'));
    for (const id of btn) { click(id); await sleep(600); if (has(t('installer.disk.freeUnderstand'))) break; }
    step('T1: its button goes to the free space', has(t('installer.disk.freeUnderstand')) && !has(T('title')));
    await mode('modeErase');
    await erase();
    await next();
    step('T1: Next stays off without the tick', !user() && has(t('installer.disk.typeName', { name: 'nvme0n1' })));
    await toggleBefore(T('toggle'));
    await shot('erase-ticked');
    await next();
    step('T1: with the tick it goes on', user());
    await typeIn(t('installer.user.fullnameHint'), 'Ana Test');
    const tab = async () => { globalThis.__lordKey(15, 1, 'Tab', '', '', 0); globalThis.__lordKey(15, 0, 'Tab', '', '', 0); await sleep(300); };
    await tab(); await tab(); await type('x1'); await tab(); await type('x1'); await sleep(300);
    await next(); await sleep(1200);
    const p1 = P.inst.plans[P.inst.plans.length - 1] || {};
    step('T1: the plan carries the acknowledgement', p1.mode === 'erase' && p1.eraseAppleEfi === true && p1.dryRun === true, JSON.stringify(p1));
    step('T1: the summary repeats the warning', has(T('title')) && has(t('installer.warn.read')));
    await shot('summary');
    click(all(t('installer.back'))[0]); await sleep(700); click(all(t('installer.back'))[0]); await sleep(900);
    // no free space: how to make some
    P.inst.room = false;
    await reload(); await pick();
    const old = () => has(t('installer.disk.freeNo', { why: sdk.errorText('install.free.noRoom') })) || has((s) => s === t('installer.adv.refresh'));
    const room = () => has(T('room', { size: sdk.formatBytes(20 * 1024 ** 3) }));
    const noFree = () => has(T('noFree', { option: t('installer.disk.modeFree') }));
    step('T1, a full disk: one text on making room, and the warning refers to it', has(T('title')) && room() && noFree() && !old());
    await shot('erase-no-room');
    // the same disk with another system: the installer's own text on making room, and the warning refers to it
    P.inst.mac = false;
    await reload(); await pick();
    step('T1, a full disk of another system: the usual text, and the warning refers to it', has(T('title')) && !room() && noFree() && old());
    P.inst.mac = true;
    // a USB disk, and one with no EFI partition: the tick all the same, and no word of losing anything there
    for (const [what, set] of [['a USB disk', { usb: true, esp: true }], ['a disk with no EFI partition', { usb: false, esp: false }]]) {
      Object.assign(P.inst, set);
      await reload(); await pick();
      const lies = () => [T('title'), T('why'), T('back'), T('toggle')].some((x) => has(x)) || room() || noFree();
      step(`T1, ${what}: it says where those files are`, has(T('otherTitle')) && has(T('otherWhy')) && !lies());
      await reveal(T('otherTitle'));
      if (set.usb) await shot('erase-usb');
      await erase(); await next();
      step(`T1, ${what}: Next stays off without the tick`, !user());
      await toggleBefore(T('otherToggle'));
      await next();
      step(`T1, ${what}: with the tick it goes on`, user());
      await next(); await sleep(1200);
      const p4 = P.inst.plans[P.inst.plans.length - 1] || {};
      step(`T1, ${what}: the plan carries the acknowledgement`, p4.mode === 'erase' && p4.eraseAppleEfi === true);
      step(`T1, ${what}: the summary says the same`, has(T('otherTitle')) && !lies());
      P.inst.plans.push({});
      click(all(t('installer.back'))[0]); await sleep(700); click(all(t('installer.back'))[0]); await sleep(900);
    }
    Object.assign(P.inst, { usb: false, esp: true });
    // Advanced: only when the EFI partition is erased ("Simple" on the whole disk's other partition keeps it)
    P.inst.room = true;
    await reload(); await pick();
    await mode('modeAdvanced');
    await clickUntil(t('installer.adv.tpl.simple'), () => has(t('installer.adv.tpl.applied')));
    step('T1, Advanced keeping the EFI partition: no warning', !has(T('title')));
    await clickUntil((x) => x === '/boot/efi ▾', () => has(t('installer.adv.act.format', { mount: '/boot/efi' })));
    await clickUntil(t('installer.adv.act.format', { mount: '/boot/efi' }), () => has(T('title')));
    step('T1, Advanced formatting it: the same warning, naming it', has(T('title')) && has(T('keepManual', { part: 'nvme0n1p1' })) && has(T('toggle')));
    await reveal(T('toggle'));
    await shot('advanced-format');
    await typeIn('nvme0n1p1', 'nvme0n1p1');
    await toggleBefore(t('installer.manual.understand'));
    await next();
    step('T1, Advanced: Next stays off without the tick', !user());
    await toggleBefore(T('toggle'));
    await next();
    step('T1, Advanced: with the tick it goes on', user());
    await next(); await sleep(1200);
    const p3 = P.inst.plans[P.inst.plans.length - 1] || {};
    step('T1, Advanced: the plan formats it and carries the acknowledgement', p3.mode === 'manual' && p3.espFormat === true && p3.eraseAppleEfi === true, JSON.stringify(p3));
    click(all(t('installer.back'))[0]); await sleep(700); click(all(t('installer.back'))[0]); await sleep(900);
    // any other computer: as always
    P.inst.t1 = false;
    await reload(); await pick();
    await mode('modeErase');
    step('another computer: no warning', has(t('installer.disk.eraseText')) && !has(T('title')) && !has(T('toggle')));
    await erase();
    await next();
    step('another computer: Next as before', user());
    await next(); await sleep(1200);
    const p2 = P.inst.plans[P.inst.plans.length - 1] || {};
    step('another computer: the plan has no such field', p2.mode === 'erase' && !('eraseAppleEfi' in p2) && p2 !== p1, Object.keys(p2).join());
    log('done');
  })().catch((e) => log(`failed ${e && e.stack}`));
})();
